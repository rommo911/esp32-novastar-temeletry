// Wi-Fi (station, setup hotspot when unreachable), NTP, web page, local updates.
#pragma once
#include <Arduino.h>

namespace net
{
    void begin();                          // returns at once
    void setStatus(const String &json);    // shown on the web page
    String status();
    bool hotspotActive();
}
