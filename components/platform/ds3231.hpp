// DS3231 real-time clock, kept in UTC, on the sensor I2C bus (Wire1).
#pragma once
#include <time.h>

namespace ds3231
{
    bool begin();
    bool read(time_t &utc); // false if absent, never set, or its battery ran out
    bool write(time_t utc);
}
