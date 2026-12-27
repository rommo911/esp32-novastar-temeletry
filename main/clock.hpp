// System time from NTP, backed by the DS3231 when there is no internet.
#pragma once

namespace clockdev
{
    void begin(); // call before the network starts
    void tick();  // call often
    bool valid(); // system time can be trusted
    bool rtcOk();
    const char *source(); // "ntp", "rtc", "manual" or "none"
}
