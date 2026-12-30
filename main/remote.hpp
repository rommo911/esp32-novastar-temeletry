// Commands received over MQTT. See docs/mqtt-api.md.
#pragma once
#include <Arduino.h>

namespace remote
{
    struct Actions
    {
        void (*sendTelemetry)();
        void (*setManual)(int percent, bool bySms); // -1: automatic
        void (*calibrationChanged)();
        String (*telemetry)(); // for a command that did not come over MQTT
    };

    void begin(const Actions &actions);
    // where replies go: nullptr for MQTT, else a transport on the spot (Bluetooth)
    using Reply = void (*)(const char *leaf, const String &json);
    void handle(const String &message, Reply local = nullptr);
    void handleText(const String &sender, const String &text); // emergency SMS
    void tick(); // keeps or rolls back a settings change; call often
}
