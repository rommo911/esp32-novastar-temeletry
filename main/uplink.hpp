// Internet side: Wi-Fi or the mobile link, and MQTT. Every topic carries the device's own ID:
// <prefix>/<id>/{cmd,telemetry,calibration,response,status}
#pragma once
#include <Arduino.h>

namespace uplink
{
    void begin();
    bool connected();        // internet is up
    const char *internet();  // "wifi", "mobile" or "none"
    bool mqttConfigured();
    bool mqttReady();        // connected to the broker; also starts the client
    bool nextText(String &sender, String &text); // SMS received by the modem
    bool textsWork();
    bool acceptingCommands(); // connected, and the broker granted the command topic
    bool publish(const char *leaf, const String &json);
    bool nextCommand(String &command); // commands received over MQTT
    void pause(bool on);     // free memory and leave the modem alone during an update
}
