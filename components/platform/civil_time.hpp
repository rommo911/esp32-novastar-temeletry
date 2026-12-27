// UTC calendar helpers, no ESP-IDF: tested on the host.
#pragma once
#include <stdint.h>

namespace civil
{
    inline int64_t toEpoch(int year, int month, int day, int hour, int minute, int second)
    {
        year -= month <= 2;
        const int era = year / 400;
        const int yoe = year - era * 400;
        const int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
        const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        const int64_t days = (int64_t)era * 146097 + doe - 719468;
        return days * 86400 + hour * 3600 + minute * 60 + second;
    }

    inline uint8_t bcd(int value) { return (uint8_t)((value / 10) << 4 | (value % 10)); }
    inline int fromBcd(uint8_t value) { return (value >> 4) * 10 + (value & 0x0F); }
}
