#include "sht3x.hpp"
#include <Arduino.h>
#include <Wire.h>
#include "logic.hpp"
#include "board.hpp"
#include "settings.hpp"

namespace sht3x
{
    static uint8_t address = 0x44; // 0x45 with the ADDR pin high

    static bool readFrom(uint8_t from, uint8_t (&frame)[6])
    {
        // one measurement, high repeatability, no clock stretching
        Wire1.beginTransmission(from);
        Wire1.write(0x24);
        Wire1.write(0x00);
        if (Wire1.endTransmission() != 0)
            return false;
        delay(20); // 15.5 ms at most
        if (Wire1.requestFrom((int)from, 6) != 6)
            return false;
        for (uint8_t &b : frame)
            b = Wire1.read();
        return true;
    }

    bool read(float &temperature, float &humidity)
    {
        Wire1.begin((int)board::I2C_SDA, (int)board::I2C_SCL, settings::I2C_HZ);
        uint8_t frame[6];
        if (!readFrom(address, frame))
        {
            address ^= 0x44 ^ 0x45;
            if (!readFrom(address, frame))
                return false;
        }
        return logic::shtDecode(frame, temperature, humidity);
    }
}
