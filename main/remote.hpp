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
    };

    void begin(const Actions &actions);
    void handle(const String &message);
    void handleText(const String &sender, const String &text); // emergency SMS
    void tick(); // keeps or rolls back a settings change; call often
}
