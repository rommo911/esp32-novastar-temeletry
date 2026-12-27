#include "net.hpp"
#include <ArduinoOTA.h>
#include <WiFi.h>
#include <atomic>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "config.hpp"
#include "diag.hpp"
#include "portal.hpp"
#include "settings.hpp"

namespace net
{
    static SemaphoreHandle_t statusLock;
    static String latestStatus = "{}";
    static std::atomic<bool> hotspot{false};

    void setStatus(const String &json)
    {
        xSemaphoreTake(statusLock, portMAX_DELAY);
        latestStatus = json;
        xSemaphoreGive(statusLock);
    }

    String status()
    {
        xSemaphoreTake(statusLock, portMAX_DELAY);
        const String copy = latestStatus;
        xSemaphoreGive(statusLock);
        return copy;
    }

    bool hotspotActive() { return hotspot; }

    static void startHotspot()
    {
        WiFi.mode(WIFI_AP_STA);
        const String ssid = "station-" + config::deviceId();
        hotspot = WiFi.softAP(ssid.c_str(), config::get().apPass.c_str());
        if (hotspot)
            portal::hotspotStarted();
        diag::event("hotspot %s at %s", ssid.c_str(), WiFi.softAPIP().toString().c_str());
    }

    // Keeps trying the access point for ever.
    static void task(void *)
    {
        const config::Config &c = config::get();
        const bool configured = c.wifiSsid.length() > 0;
        uint32_t lastConnected = millis(), lastRetry = millis();
        if (!configured)
            startHotspot();
        while (true)
        {
            delay(10);
            const bool connected = WiFi.status() == WL_CONNECTED;
            if (connected)
            {
                lastConnected = millis();
                if (hotspot)
                {
                    portal::hotspotStopped();
                    WiFi.softAPdisconnect(true);
                    hotspot = false;
                    diag::event("hotspot closed");
                }
            }
            else if (configured && millis() - lastRetry >
                                       (hotspot && WiFi.softAPgetStationNum() > 0 ? settings::RETRY_WITH_CLIENT_MS : 30000))
            {
                lastRetry = millis(); // retrying changes channel, so rarely while a phone is on the hotspot
                WiFi.disconnect();
                WiFi.begin(c.wifiSsid.c_str(), c.wifiPass.c_str());
            }
            if (!connected && !hotspot && millis() - lastConnected > settings::AP_FALLBACK_AFTER_MS)
            {
                startHotspot();
                lastConnected = millis();
            }
            if (c.otaPass.length() > 0)
                ArduinoOTA.handle();
            portal::handle();
        }
    }

    void begin()
    {
        const config::Config &c = config::get();
        statusLock = xSemaphoreCreateMutex();
        WiFi.onEvent([](arduino_event_id_t event, arduino_event_info_t info) {
            static int reason = 0; // a dead access point is retried for ever: say it once
            if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP)
            {
                reason = 0;
                diag::event("wifi up %s, %d dBm", WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
            }
            else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED && info.wifi_sta_disconnected.reason != reason)
                diag::event("wifi down, reason %d", reason = info.wifi_sta_disconnected.reason);
        });
        WiFi.setHostname(("station-" + config::deviceId()).c_str());
        WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(false); // the task retries, so the hotspot is left in peace
        if (c.wifiSsid.length() > 0)
            WiFi.begin(c.wifiSsid.c_str(), c.wifiPass.c_str());
        configTzTime(settings::TIMEZONE, settings::NTP_SERVER, settings::NTP_SERVER_2, settings::NTP_SERVER_3);
        portal::begin();
        if (c.otaPass.length() > 0)
        {
            ArduinoOTA.setHostname(("station-" + config::deviceId()).c_str());
            ArduinoOTA.setPassword(c.otaPass.c_str());
            ArduinoOTA.begin();
        }
        xTaskCreate(task, "net", 10000, nullptr, 2, nullptr);
    }
}
