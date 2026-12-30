// The battery-backed clock on the I2C bus: DS1307, or DS3231 by build option. Keeps UTC.
#pragma once
#include <time.h>

namespace rtc_chip
{
    // both take over a second: a clock is only believed once seen counting
    bool read(time_t &utc);  // false if absent, unset, stopped or unreliable
    bool write(time_t utc);  // also starts a stopped clock; false if it does not keep it
}
