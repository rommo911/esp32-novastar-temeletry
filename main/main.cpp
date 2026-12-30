// Measure ambient light, set the H2 screen brightness, report over MQTT.
// Fallbacks: no sensor -> sun position; no NTP -> RTC; no time at all -> fixed value.
#include <Arduino.h>
#include <ArduinoJson.h>
#include "apds9900.hpp"
#include "ble.hpp"
#include "board.hpp"
#include "calibration.hpp"
#include "clock.hpp"
#include "config.hpp"
#include "diag.hpp"
#include "dht.hpp"
#include "sht3x.hpp"
#include "esp_app_desc.h"
#include "esp_task_wdt.h"
#include "indicator.hpp"
#include "logic.hpp"
#include "novastar.hpp"
#include "remote.hpp"
#include "settings.hpp"
#include "sun_table_aleppo.hpp"
#include "updater.hpp"
#include "uplink.hpp"
#include "WiFi.h"
#include <Wire.h>
#include "net.hpp"

static float smoothedLux = -1; // drives the brightness
static float measuredLux = 0;  // the latest reading, which is what gets reported
static bool sensorOk = false;
static bool h2Ok = false;
static int sent = -1;    // last brightness the H2 accepted
static int manual = -1;  // set by MQTT or SMS; -1 = automatic
static bool manualBySms = false;
static uint32_t lastSend = 0, lastReading = 0, lastFailure = 0;
static int reportedByH2 = -1, reportedScreen = -1; // read back from the H2, -1 when unknown
static uint32_t lastReadBack = 0;
static float temperature = 0, humidity = 0;
static int climateFailures = 3; // unknown until the first good read
static logic::Bands bands;
static logic::Fade fade;
static bool fading = false; // on the way to a new level
static bool saturated = false;
static bool sendTelemetry = true;
static bool applyNow = false; // a command changed the level: do not wait for the next sensor tick
static bool rolledBack = false;
static const char *basis = "none"; // what the brightness is based on

// keep arduino-esp32 from confirming a new OTA image before we have tested it
extern "C" bool verifyRollbackLater() { return true; }

static int fallbackBrightness()
{
    if (!clockdev::valid())
    {
        basis = "no-clock";
        return config::get().fallbackNoClock;
    }
    basis = "sun-table";
    return logic::isDay(SUN_ALEPPO, time(nullptr)) ? config::get().fallbackDay : config::get().fallbackNight;
}

static void measure()
{
    apds9900::Reading reading;
    static bool started = false;
    static uint32_t lastTry = 0;
    if (!started)
    {
        if (lastTry != 0 && millis() - lastTry < 30000) // an absent sensor is asked less often
            return;
        lastTry = millis();
        started = apds9900::begin();
    }
    if (!started || !apds9900::read(reading))
    {
        started = false;
        return;
    }
    float lux = reading.lux * (config::get().luxPercent / 100.0f);
    saturated = reading.saturated;
    if (saturated) // brighter than we can measure: count it as the top range
    {
        const logic::Profile &p = calibration::active();
        lux = fmaxf(lux, 2 * p.rows[p.count - 1].from);
    }
    const float weight = logic::smoothingWeight(settings::SENSOR_PERIOD_MS / 1000.0f, config::get().smoothingS);
    smoothedLux = smoothedLux < 0 ? lux : smoothedLux + weight * (lux - smoothedLux);
    measuredLux = lux;
    lastReading = millis();
}

// Ask the H2 what it really uses. A difference (someone changed it, or the H2
// restarted) is corrected by writing again soon.
static void confirm()
{
    lastReadBack = millis();
    int value, screen;
    const bool read = novastar::readBrightness(value, screen);
    reportedByH2 = read ? value : -1;
    reportedScreen = read ? screen : -1;
    if (read)
        h2Ok = true;
    else if (!novastar::answered()) // an H2 that only refuses the read can still be controlled
        h2Ok = false;
    if (reportedByH2 >= 0 && reportedByH2 != sent)
    {
        diag::event("H2 reports %d, expected %d: writing again", reportedByH2, sent);
        lastSend = millis() - settings::RESEND_MS + 30000;
    }
}

static void control()
{
    sensorOk = smoothedLux >= 0 && millis() - lastReading < 60000;
    if (!sensorOk && millis() < 60000)
        return; // give the sensor a chance before falling back

    int target;
    if (sensorOk)
    {
        const logic::Profile &p = calibration::active();
        target = p.rows[bands.update(p, smoothedLux, millis())].percent;
        basis = "sensor";
    }
    else
    {
        bands.reset();
        target = fallbackBrightness();
    }
    // a level set by hand applies at once
    if (manual >= 0)
        fade.reset();
    const uint32_t fadeMs = config::get().fadeAuto ? logic::Fade::AUTO : config::get().fadeS * 1000;
    const int next = manual >= 0 ? manual : fade.update(sent, target, millis(), fadeMs);
    fading = manual < 0 && next != target;
    if (manual >= 0)
        basis = manualBySms ? "sms" : "manual";
    if (next == sent && millis() - lastSend < settings::RESEND_MS)
        return;
    if (WiFi.status() != WL_CONNECTED)
    {
        h2Ok = false;
        return;
    }
    if (lastFailure != 0 && millis() - lastFailure < 15000)
        return;
    h2Ok = novastar::setBrightness(next);
    lastFailure = h2Ok ? 0 : millis();
    if (h2Ok)
    {
        if (next != sent && !fading) // a fade is logged once, where it ends
            diag::event("brightness %d (%s, lux %.0f, profile %d)", next, basis, sensorOk ? smoothedLux : -1.0f,
                        calibration::activeNumber());
        sent = next;
        lastSend = millis();
        confirm();
    }
}

static String telemetry()
{
    JsonDocument doc;
    doc["id"] = config::deviceId();
    doc["name"] = config::get().name;
    doc["board"] = board::ID;
    doc["version"] = esp_app_get_description()->version;
    doc["update"] = updater::result();
    doc["config_trial"] = config::trialPending();
    doc["config_rolled_back"] = rolledBack;
    if (sensorOk)
        doc["lux"] = serialized(String(measuredLux, 1));
    doc["sensor_ok"] = sensorOk;
    doc["saturated"] = saturated;
    doc["profile"] = calibration::activeNumber();
    doc["brightness"] = sent;
    if (reportedByH2 >= 0)
        doc["h2_brightness"] = reportedByH2;
    if (reportedScreen >= 0)
        doc["h2_screen_brightness"] = reportedScreen;
    doc["h2_confirmed"] = sent >= 0 && reportedByH2 == sent;
    doc["basis"] = basis;
    if (climateFailures < 3)
    {
        doc["temperature_c"] = serialized(String(temperature, 1));
        doc["humidity_pct"] = serialized(String(humidity, 1));
    }
    doc["dht_ok"] = climateFailures < 3;
    doc["rtc_ok"] = clockdev::rtcOk();
    if (ble::state())
        doc["bluetooth"] = ble::state();
    doc["clock"] = clockdev::source();
    doc["h2_ok"] = h2Ok;
    doc["sms_ready"] = config::get().smsPass.length() > 0 && uplink::textsWork();
    doc["wifi_rssi"] = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
    if (WiFi.status() == WL_CONNECTED)
        doc["wifi_ip"] = WiFi.localIP().toString(); // the station's own web page
    doc["internet"] = uplink::internet();
    doc["uptime_s"] = millis() / 1000;
    String json;
    serializeJson(doc, json);
    return json;
}

static void requestTelemetry()
{
    if (sent >= 0 && WiFi.status() == WL_CONNECTED)
        confirm();
    sendTelemetry = true;
}

static void setManual(int percent, bool bySms)
{
    manual = percent;
    manualBySms = bySms;
    applyNow = true;
}

static void calibrationChanged() { bands.reset(); }

static void readClimate()
{
    float t, h;
    if (board::CLIMATE_DHT ? dht::read(t, h) : sht3x::read(t, h))
    {
        temperature = t;
        humidity = h;
        climateFailures = 0;
    }
    else if (climateFailures < 3)
        climateFailures++;
}

// what was seen on the H2 is worthless once Wi-Fi is gone
static void forgetH2()
{
    h2Ok = false;
    reportedByH2 = reportedScreen = -1;
}

static void logChanges()
{
    static int sensor = -1, climate = -1;
    static const char *clock = "";
    if (millis() > 60000 && sensor != sensorOk)
        diag::event("light sensor %s", (sensor = sensorOk) ? "working" : "not available");
    if (millis() > 60000 && climate != (climateFailures < 3))
        diag::event("temperature sensor %s", (climate = climateFailures < 3) ? "working" : "not available");
    if (strcmp(clock, clockdev::source()) != 0)
        diag::event("clock from %s", clock = clockdev::source());
}

// LED shows the worst current problem; the buzzer sounds once when a fault appears
static void report()
{
    const bool wifi = WiFi.status() == WL_CONNECTED;
    const bool degraded = !sensorOk || climateFailures >= 3 || !clockdev::rtcOk() || !uplink::connected();
    indicator::show(!wifi       ? indicator::Status::NoWifi
                    : !h2Ok     ? indicator::Status::NoScreen
                    : degraded  ? indicator::Status::Degraded
                                : indicator::Status::Ok);
    static bool sensorWas = true, screenWas = true;
    if (millis() < 60000)
        return;
    if (sensorWas && !sensorOk)
        indicator::beep(2);
    if (screenWas && !h2Ok)
        indicator::beep(3);
    sensorWas = sensorOk;
    screenWas = h2Ok;
}

// restart the device if the main loop ever stops
static void startWatchdog()
{
    const esp_task_wdt_config_t config = {.timeout_ms = 60000, .idle_core_mask = 0, .trigger_panic = true};
    if (esp_task_wdt_reconfigure(&config) != ESP_OK)
        esp_task_wdt_init(&config);
    esp_task_wdt_add(nullptr);
}

// a new image is kept once it can be reached again
static bool netProven()
{
    return uplink::mqttConfigured() ? uplink::mqttReady() : millis() > 60000 && uplink::connected();
}

// shows what is really wired to the sensor bus
static void printI2cDevices()
{
    String found;
    for (uint8_t address = 0x08; address < 0x78; address++)
    {
        Wire1.beginTransmission(address);
        if (Wire1.endTransmission() == 0)
            found += " 0x" + String(address, HEX);
    }
    diag::event("I2C devices:%s", found.c_str());
}

extern "C" void app_main(void)
{
    initArduino();
    Serial.begin(115200);
    diag::begin();
    config::load();
    rolledBack = config::rolledBack();
    remote::begin({requestTelemetry, setManual, calibrationChanged, telemetry});
    updater::begin(netProven);
    diag::event("station %s (%s) %s", config::deviceId().c_str(), board::ID, esp_app_get_description()->version);

    indicator::begin();
    indicator::beep(1);
    calibration::begin();
    clockdev::begin();
    printI2cDevices();
    uplink::begin();
    net::begin();
    ble::begin();
    startWatchdog();

    uint32_t lastSensor = 0, lastClimate = 0, lastTelemetry = 0;
    while (true)
    {
        esp_task_wdt_reset();
        static uint32_t previous = millis();
        if (millis() - previous > 3000) // commands and the watchdog wait while this loop is busy
            diag::event("main loop was busy for %lu ms", (unsigned long)(millis() - previous));
        previous = millis();
        clockdev::tick();
        indicator::tick();
        updater::tick();
        remote::tick();
        static const char *reported = nullptr;
        if (reported != updater::result()) // tell the server how an update check went
        {
            sendTelemetry = sendTelemetry || reported != nullptr;
            diag::event("update: %s", updater::result());
            reported = updater::result();
        }
        if (millis() - lastClimate >= settings::CLIMATE_PERIOD_MS)
        {
            lastClimate = millis();
            readClimate();
        }
        if (millis() - lastSensor >= settings::SENSOR_PERIOD_MS)
        {
            lastSensor = millis();
            measure();
            if (WiFi.status() != WL_CONNECTED)
                forgetH2();
            control();
            if (sent >= 0 && WiFi.status() == WL_CONNECTED && millis() - lastReadBack >= 60000)
                confirm();
            report();
            logChanges();
            net::setStatus(telemetry());
        }
        if (applyNow)
        {
            applyNow = false;
            control();
            sendTelemetry = true;
        }
        // light and temperature are reported when they move: light within seconds,
        // temperature once a minute at most
        static float toldLux = -1, toldTemperature = 0;
        static bool toldSensor = false, toldClimate = false;
        const bool climate = climateFailures < 3;
        if ((millis() - lastTelemetry >= settings::LIGHT_REPORT_MS && sensorOk && logic::lightChanged(measuredLux, toldLux)) ||
            (millis() - lastTelemetry >= 60000 && (sensorOk != toldSensor || climate != toldClimate ||
                                                   (climate && logic::temperatureChanged(temperature, toldTemperature)))))
            sendTelemetry = true;
        // the server hears of a change at once, not at the next period
        static int toldLevel = -1;
        static bool toldH2 = false;
        if ((sent != toldLevel && !fading) || h2Ok != toldH2)
        {
            toldLevel = sent;
            toldH2 = h2Ok;
            sendTelemetry = true;
        }
        if (uplink::connected() && (sendTelemetry || millis() - lastTelemetry >= (uint32_t)config::get().telemetryS * 1000))
        {
            if (uplink::publish("telemetry", telemetry()))
            {
                lastTelemetry = millis();
                sendTelemetry = false;
                toldSensor = sensorOk;
                toldClimate = climate;
                toldLux = measuredLux;
                toldTemperature = temperature;
            }
        }
        String command;
        if (uplink::nextCommand(command))
            remote::handle(command);
        String sender;
        if (uplink::nextText(sender, command))
            remote::handleText(sender, command);
        ble::tick(uplink::mqttConfigured() ? uplink::mqttReady() : uplink::connected());
        if (ble::nextCommand(command))
            remote::handle(command, ble::send);
        delay(20);
    }
}
