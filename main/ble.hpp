// Setup over Bluetooth LE, a build option. Takes the same commands as MQTT.
// A board with a modem offers it only while the station is offline.
// Protocol: docs/ble.md
#pragma once
#include <Arduino.h>
#include "sdkconfig.h"

namespace ble
{
#ifdef CONFIG_STATION_BLE
    void begin();
    void tick(bool online);                             // call often
    bool nextCommand(String &command);                  // from a paired phone
    const char *state();                                // nullptr without Bluetooth
    void send(const char *leaf, const String &json);    // to that phone
#else
    inline void begin() {}
    inline void tick(bool) {}
    inline const char *state() { return nullptr; }
    inline bool nextCommand(String &) { return false; }
    inline void send(const char *, const String &) {}
#endif
}
