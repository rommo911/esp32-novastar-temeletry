#include "ds3231.hpp"
#include <Arduino.h>
#include <Wire.h>
#include "civil_time.hpp"
#include "board.hpp"
#include "diag.hpp"

namespace ds3231
{
    static constexpr uint8_t ADDRESS = 0x68, TIME = 0x00, STATUS = 0x0F, OSCILLATOR_STOPPED = 0x80;

    static bool readRegisters(uint8_t reg, uint8_t *buf, size_t len)
    {
        Wire1.beginTransmission(ADDRESS);
        Wire1.write(reg);
        if (Wire1.endTransmission(false) != 0 || Wire1.requestFrom((int)ADDRESS, (int)len) != len)
            return false;
        for (size_t i = 0; i < len; i++)
            buf[i] = Wire1.read();
        return true;
    }

    static bool writeRegisters(uint8_t reg, const uint8_t *buf, size_t len)
    {
        Wire1.beginTransmission(ADDRESS);
        Wire1.write(reg);
        Wire1.write(buf, len);
        return Wire1.endTransmission() == 0;
    }

    bool begin()
    {
        Wire1.begin((int)board::I2C_SDA, (int)board::I2C_SCL, 100000);
        uint8_t first, second;
        if (!readRegisters(TIME, &first, 1))
            return false;
        delay(1200);
        if (!readRegisters(TIME, &second, 1))
            return false;
        // a stopped clock would hand out an old time for ever
        static bool reported = false;
        if (first == second && !reported)
        {
            reported = true;
            diag::event("the device at 0x68 does not count time, ignored");
        }
        return first != second;
    }

    bool read(time_t &utc)
    {
        uint8_t status, r[7];
        if (!readRegisters(STATUS, &status, 1) || (status & OSCILLATOR_STOPPED) || !readRegisters(TIME, r, 7))
            return false;
        const int year = 2000 + civil::fromBcd(r[6]);
        const int month = civil::fromBcd(r[5] & 0x1F), day = civil::fromBcd(r[4] & 0x3F);
        if (year < 2026 || month < 1 || month > 12 || day < 1 || day > 31)
            return false;
        utc = civil::toEpoch(year, month, day, civil::fromBcd(r[2] & 0x3F), civil::fromBcd(r[1] & 0x7F),
                             civil::fromBcd(r[0] & 0x7F));
        return true;
    }

    bool write(time_t utc)
    {
        tm t;
        gmtime_r(&utc, &t);
        const uint8_t r[7] = {civil::bcd(t.tm_sec), civil::bcd(t.tm_min), civil::bcd(t.tm_hour), civil::bcd(t.tm_wday + 1),
                              civil::bcd(t.tm_mday), civil::bcd(t.tm_mon + 1), civil::bcd(t.tm_year - 100)};
        uint8_t status;
        if (!writeRegisters(TIME, r, 7) || !readRegisters(STATUS, &status, 1))
            return false;
        status &= ~OSCILLATOR_STOPPED;
        return writeRegisters(STATUS, &status, 1);
    }
}
