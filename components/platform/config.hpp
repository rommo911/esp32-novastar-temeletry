// Settings entered on the web page and kept in NVS. Read once at start; saving
// restarts the device, so nothing changes under a running task.
#pragma once
#include <Arduino.h>

namespace config
{
    struct Config
    {
        String name, wifiSsid, wifiPass, apPass, webUser, webPass, otaPass;
        String h2Host, h2Pid, apn, simPin, mqttUri, mqttUser, mqttPass, topicPrefix, updateRepo;
        String smsPass, blePin;
        int h2Port, h2Device, h2Screen, autoUpdate;
        int useSim = 0, preferWifi = 0; // stay 0 on boards without a modem
        int luxPercent, smoothingS, fadeAuto, fadeS, fallbackDay, fallbackNight, fallbackNoClock, telemetryS, buzzer;
    };

    enum class Type
    {
        Text,
        Secret, // never shown again; an empty entry keeps the old value
        Number,
        Flag
    };

    struct Field
    {
        const char *key; // NVS key and form name, 15 characters at most
        const char *label;
        Type type;
        String Config::*text;
        int Config::*number;
        const char *factory;
        int min, max; // length for text, value for numbers
        bool remote;  // may be changed over MQTT
    };

    extern const Field FIELDS[];
    extern const int FIELD_COUNT;

    void load();
    const Config &get();
    const String &deviceId(); // from the chip's factory MAC, unique per unit
    bool passwordsChanged();  // false until the factory passwords are replaced

    // Checks one value and puts it in "next". nullptr on success, else the reason.
    const char *assign(Config &next, const Field &field, const String &value);
    const Field *find(const char *key);
    bool differs(const Config &next);
    void save(const Config &next); // takes effect at the next start

    // A remote change is on trial: if the station cannot get back to the broker
    // with it, the previous settings are restored.
    void saveOnTrial(const Config &next);
    bool trialPending();
    void endTrial(bool keep);
    bool rolledBack(); // the last remote change was undone
}
