#include "clock.hpp"
#include <Arduino.h>
#include <atomic>
#include <sys/time.h>
#include "esp_sntp.h"
#include "ds3231.hpp"

namespace clockdev
{
    static constexpr time_t EARLIEST = 1767225600; // 2026-01-01, anything older is an unset clock
    static constexpr uint32_t RETRY_MS = 60 * 1000;
    static constexpr uint32_t STALE_MS = 6 * 60 * 60 * 1000;

    static std::atomic<bool> ntpArrived{false};
    static bool present = false;
    static const char *from = "none";
    static uint32_t lastNtp = 0, lastRtcRead = 0;

    static void onNtp(timeval *)
    {
        ntpArrived = true; // I2C is not touched from the network task
    }

    static void fromRtc()
    {
        lastRtcRead = millis();
        time_t utc;
        if (!present)
            present = ds3231::begin();
        if (present && ds3231::read(utc))
        {
            const timeval tv = {utc, 0};
            settimeofday(&tv, nullptr);
            from = "rtc";
        }
    }

    void begin()
    {
        sntp_set_time_sync_notification_cb(onNtp);
        fromRtc();
    }

    void tick()
    {
        if (ntpArrived.exchange(false))
        {
            from = "ntp";
            lastNtp = millis();
            if (!present)
                present = ds3231::begin();
            if (present && !ds3231::write(time(nullptr)))
                present = false;
            return;
        }
        // no clock yet, or NTP silent for hours: take the time from the RTC
        const bool ntpFresh = lastNtp != 0 && millis() - lastNtp < STALE_MS;
        const uint32_t wait = valid() ? STALE_MS : RETRY_MS;
        if (!ntpFresh && millis() - lastRtcRead > wait)
            fromRtc();
    }

    bool valid()
    {
        return time(nullptr) > EARLIEST;
    }

    bool rtcOk()
    {
        return present;
    }

    const char *source()
    {
        if (!valid())
            return "none";
        return strcmp(from, "none") == 0 ? "manual" : from; // set from the web page or the modem
    }
}
