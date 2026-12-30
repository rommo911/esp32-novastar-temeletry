#include "rtc_chip.hpp"
#include <Arduino.h>
#include <RTClib.h>
#include <Wire.h>
#include "board.hpp"
#include "settings.hpp"
#include "diag.hpp"
#include "sdkconfig.h"

namespace rtc_chip
{
#ifdef CONFIG_STATION_RTC_DS3231
    static RTC_DS3231 chip;
    static bool stopped() { return chip.lostPower(); }
#else
    static RTC_DS1307 chip;
    static bool stopped() { return !chip.isrunning(); }
#endif

    static bool present()
    {
        Wire1.begin((int)board::I2C_SDA, (int)board::I2C_SCL, settings::I2C_HZ);
        return chip.begin(&Wire1);
    }

    // a refused transfer gives an impossible date: read again
    static DateTime sample()
    {
        for (int i = 0; i < 4; i++)
        {
            const DateTime now = chip.now();
            if (now.isValid())
                return now;
        }
        return chip.now();
    }

    // two readings a moment apart: a stopped clock or a bad bus gives nonsense
    static bool counting(time_t &utc)
    {
        const DateTime first = sample();
        delay(1200);
        const DateTime second = sample();
        const uint32_t step = second.unixtime() - first.unixtime();
        utc = second.unixtime();
        return first.isValid() && second.isValid() && step >= 1 && step <= 2;
    }

    static bool report(bool good)
    {
        static bool reported = false;
        if (!good && !reported)
        {
            reported = true;
            diag::event("the clock chip does not keep time, ignored");
        }
        return good;
    }

    static constexpr int ATTEMPTS = 3; // the odd transfer fails on poor wires

    bool read(time_t &utc)
    {
        bool answered = false;
        for (int attempt = 0; attempt < ATTEMPTS; attempt++)
        {
            if (!present() || stopped())
                continue;
            answered = true;
            if (counting(utc) && utc >= 1767225600) // 2026-01-01
                return true;
        }
        return answered && report(false);
    }

    bool write(time_t utc)
    {
        const uint32_t start = millis();
        bool answered = false;
        for (int attempt = 0; attempt < ATTEMPTS; attempt++)
        {
            if (!present())
                continue;
            answered = true;
            const time_t now = utc + (millis() - start) / 1000;
            chip.adjust(DateTime((uint32_t)now));
            time_t back;
            if (counting(back) && back >= now && back - now <= 4)
                return true;
        }
        return answered && report(false);
    }
}
