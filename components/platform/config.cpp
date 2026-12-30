#include "config.hpp"
#include "sdkconfig.h"
#include <Preferences.h>
#include "esp_mac.h"
#include "rules.hpp"

namespace config
{
    static constexpr const char *FACTORY_WEB_PASSWORD = "admin-setup";
    static constexpr const char *FACTORY_AP_PASSWORD = "station-setup";
#ifdef CONFIG_STATION_BLE
    static constexpr const char *FACTORY_BLE_PIN = "123456";
#endif

    static Config current;
    static String id;
    static bool trialEnded = false;

#define TEXT(key, label, member, factory, min, max) {key, label, Type::Text, &Config::member, nullptr, factory, min, max, true}
#define SECRET(key, label, member, factory, min, max) {key, label, Type::Secret, &Config::member, nullptr, factory, min, max, true}
#define NUMBER(key, label, member, factory, min, max) {key, label, Type::Number, nullptr, &Config::member, factory, min, max, true}
#define FLAG(key, label, member, factory) {key, label, Type::Flag, nullptr, &Config::member, factory, 0, 1, true}

    const Field FIELDS[] = {
        TEXT("name", "Screen or site name", name, "", 0, 40),
        TEXT("wifi_ssid", "Wi-Fi name (the H2's access point)", wifiSsid, "", 0, 32),
        SECRET("wifi_pass", "Wi-Fi password", wifiPass, "", 8, 63),
        SECRET("ap_pass", "Setup hotspot password", apPass, FACTORY_AP_PASSWORD, 8, 63),
        TEXT("web_user", "Web page user", webUser, "admin", 1, 32),
        SECRET("web_pass", "Web page password", webPass, FACTORY_WEB_PASSWORD, 8, 63),
        SECRET("ota_pass", "Local network update password (none: disabled)", otaPass, "", 8, 63),
#ifdef CONFIG_STATION_BLE
        SECRET("ble_pin", "Bluetooth pairing code, 6 digits", blePin, FACTORY_BLE_PIN, 6, 6),
#endif
        TEXT("h2_host", "NovaStar H2 address", h2Host, "192.168.1.50", 1, 64),
        NUMBER("h2_port", "H2 port", h2Port, "8000", 1, 65535),
        TEXT("h2_pid", "H2 OpenAPI project ID", h2Pid, "", 0, 64),
        NUMBER("h2_device", "H2 device ID", h2Device, "0", 0, 255),
        NUMBER("h2_screen", "H2 screen ID", h2Screen, "0", 0, 255),
#ifndef CONFIG_STATION_MODEM_NONE
        FLAG("use_sim", "Internet over the SIM (off: over Wi-Fi)", useSim, "1"),
        FLAG("prefer_wifi", "Use Wi-Fi internet when it works, the SIM only as backup", preferWifi, "1"),
        TEXT("apn", "SIM APN", apn, "", 0, 64),
        SECRET("sim_pin", "SIM PIN (none if not locked)", simPin, "", 4, 8),
#endif
        TEXT("mqtt_uri", "MQTT broker, mqtts://host:8883", mqttUri, "", 0, 128),
        TEXT("mqtt_user", "MQTT user", mqttUser, "", 0, 64),
        SECRET("mqtt_pass", "MQTT password", mqttPass, "", 0, 128),
        TEXT("topic", "MQTT topic prefix", topicPrefix, "stations", 1, 64),
        // web page only: whoever sets this decides which firmware the station runs
        {"upd_repo", "Firmware updates from GitHub (owner/name)", Type::Text, &Config::updateRepo, nullptr,
         "rommo911/esp32-novastar-temeletry", 0, 100, false},
        FLAG("upd_auto", "Install new releases automatically", autoUpdate, "1"),
#ifndef CONFIG_STATION_MODEM_NONE
        SECRET("sms_pass", "Emergency SMS password; when set, texts are read and deleted", smsPass, "", 6, 20),
#endif
        NUMBER("lux_pct", "Light reading correction for a filter, percent", luxPercent, "100", 1, 100000),
        NUMBER("smooth_s", "Light smoothing, seconds (0: none)", smoothingS, "9", 0, 600),
        FLAG("fade_auto", "Fade to a new brightness at 1 % per second", fadeAuto, "1"),
        NUMBER("fade_s", "Otherwise fade over this many seconds (0: at once)", fadeS, "0", 0, 600),
        NUMBER("fb_day", "Brightness by day if the sensor fails", fallbackDay, "80", 0, 100),
        NUMBER("fb_night", "Brightness by night if the sensor fails", fallbackNight, "20", 0, 100),
        NUMBER("fb_noclk", "Brightness with no sensor and no clock", fallbackNoClock, "50", 0, 100),
        NUMBER("tele_s", "Telemetry at least every, seconds", telemetryS, "3600", 30, 86400),
#if CONFIG_STATION_PIN_BUZZER >= 0
        FLAG("buzzer", "Buzzer", buzzer, "1"),
#endif
    };
    const int FIELD_COUNT = sizeof(FIELDS) / sizeof(FIELDS[0]);

    void load()
    {
        uint8_t mac[6] = {};
        esp_efuse_mac_get_default(mac);
        char text[13];
        snprintf(text, sizeof(text), "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        id = text;

        Preferences pref;
        pref.begin("cfg", false);
        for (int i = 0; i < FIELD_COUNT; i++)
        {
            const Field &f = FIELDS[i];
            if (f.text)
                current.*f.text = f.factory;
            else
                current.*f.number = atoi(f.factory);
            if (!pref.isKey(f.key))
                continue;
            const String value = f.text ? pref.getString(f.key) : String(pref.getInt(f.key));
            if (assign(current, f, value))
                Serial.printf("setting %s is invalid, using the default\n", f.key);
        }
    }

    const Config &get() { return current; }

    const String &deviceId() { return id; }

    bool passwordsChanged()
    {
#ifdef CONFIG_STATION_BLE
        if (current.blePin == FACTORY_BLE_PIN)
            return false;
#endif
        return current.webPass != FACTORY_WEB_PASSWORD && current.apPass != FACTORY_AP_PASSWORD;
    }

    const Field *find(const char *key)
    {
        for (int i = 0; i < FIELD_COUNT; i++)
            if (strcmp(FIELDS[i].key, key) == 0)
                return &FIELDS[i];
        return nullptr;
    }

    const char *assign(Config &next, const Field &f, const String &value)
    {
        if (f.type == Type::Number || f.type == Type::Flag)
        {
            long number;
            if (!rules::parseNumber(value.c_str(), f.min, f.max, number))
                return "out of range";
            next.*f.number = number;
            return nullptr;
        }
        const String key = f.key;
        // an empty one would open the hotspot or remove the login
        if (value.length() == 0 && (key == "web_pass" || key == "ap_pass" || key == "ble_pin"))
            return "cannot be empty";
        if (!rules::validText(value.c_str(), f.min, f.max))
            return "wrong length or character";
        if (key == "ble_pin" && !rules::validPin(value.c_str()))
            return "6 digits";
        if (key == "upd_repo" && !rules::validRepo(value.c_str()))
            return "use owner/name, as on GitHub";
        if (key == "mqtt_uri" && !rules::validBroker(value.c_str()))
            return "use mqtts://host:port";
        if (key == "topic" && !rules::validTopic(value.c_str()))
            return "no spaces, # or +, and no slash at either end";
        if (key == "h2_host" && !rules::validHost(value.c_str()))
            return "use an IP address or a host name";
        if (key == "apn" && !rules::validApn(value.c_str()))
            return "letters, digits, dots and dashes only";
        if (key == "sim_pin" && !rules::validPin(value.c_str()))
            return "4 to 8 digits";
        if (key == "web_user" && value.indexOf(':') >= 0)
            return "no colon"; // the browser login cannot carry it
        if (key == "sms_pass" && value.indexOf(' ') >= 0)
            return "no spaces";
        if (key == "h2_pid" && value.indexOf(' ') >= 0)
            return "no spaces";
        next.*f.text = value;
        return nullptr;
    }

    static bool differs(const Config &next, const Field &f)
    {
        return f.text ? next.*f.text != current.*f.text : next.*f.number != current.*f.number;
    }

    bool differs(const Config &next)
    {
        for (int i = 0; i < FIELD_COUNT; i++)
            if (differs(next, FIELDS[i]))
                return true;
        return false;
    }

    static void put(Preferences &pref, const Field &f, const Config &from)
    {
        if (f.text)
            pref.putString(f.key, from.*f.text);
        else
            pref.putInt(f.key, from.*f.number);
    }

    void save(const Config &next)
    {
        Preferences pref;
        pref.begin("cfg", false);
        for (int i = 0; i < FIELD_COUNT; i++)
            if (differs(next, FIELDS[i]))
                put(pref, FIELDS[i], next);
    }

    void saveOnTrial(const Config &next)
    {
        Preferences old;
        old.begin("cfg_old", false);
        old.clear();
        for (int i = 0; i < FIELD_COUNT; i++)
            if (differs(next, FIELDS[i]))
                put(old, FIELDS[i], current);
        old.putBool("trial", true); // set before the new values, so a power cut cannot skip it
        save(next);
    }

    bool trialPending()
    {
        static int pending = -1; // NVS is read once; this is asked on every loop
        if (pending < 0)
        {
            Preferences old;
            old.begin("cfg_old", false);
            pending = old.getBool("trial", false);
        }
        return pending == 1 && !trialEnded;
    }

    void endTrial(bool keep)
    {
        Preferences old, pref;
        old.begin("cfg_old", false);
        if (!keep)
        {
            pref.begin("cfg", false);
            for (int i = 0; i < FIELD_COUNT; i++)
            {
                const Field &f = FIELDS[i];
                if (!old.isKey(f.key))
                    continue;
                if (f.text)
                    pref.putString(f.key, old.getString(f.key));
                else
                    pref.putInt(f.key, old.getInt(f.key));
            }
        }
        old.clear();
        old.putBool("rolled", !keep);
        trialEnded = true;
    }

    bool rolledBack()
    {
        Preferences old;
        old.begin("cfg_old", false);
        return old.getBool("rolled", false);
    }
}
