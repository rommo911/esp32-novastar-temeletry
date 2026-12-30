#include "apds9900.hpp"
#include <Arduino.h>
#include <Wire.h>
#include "logic.hpp"
#include "board.hpp"
#include "settings.hpp"

namespace apds9900
{
    static constexpr uint8_t ADDRESS = 0x39;
    static constexpr uint8_t ENABLE = 0x00, ATIME = 0x01, CONTROL = 0x0F, ID = 0x12, CH0 = 0x14, CH1 = 0x16;
    static constexpr uint8_t COMMAND = 0x80, AUTO_INCREMENT = 0xA0;
    static constexpr uint8_t ATIME_100MS = 0xDB; // 37 cycles, 100.64 ms
    static constexpr float INTEGRATION_MS = 100.64f;
    static constexpr uint16_t FULL_SCALE = 37887;

    static bool highGain = true; // 16x at night, 1x in daylight

    static bool write(uint8_t reg, uint8_t value)
    {
        Wire1.beginTransmission(ADDRESS);
        Wire1.write(COMMAND | reg);
        Wire1.write(value);
        return Wire1.endTransmission() == 0;
    }

    static bool read(uint8_t reg, uint8_t *buf, size_t len)
    {
        Wire1.beginTransmission(ADDRESS);
        Wire1.write(AUTO_INCREMENT | reg);
        if (Wire1.endTransmission(false) != 0 || Wire1.requestFrom((int)ADDRESS, (int)len) != len)
            return false;
        for (size_t i = 0; i < len; i++)
            buf[i] = Wire1.read();
        return true;
    }

    // AGAIN bits: 0 = 1x, 2 = 16x. PDIODE must be 0b10 (bits 5:4).
    static bool applyGain()
    {
        if (!write(CONTROL, 0x20 | (highGain ? 2 : 0)))
            return false;
        // restart the ALS so the next result uses the new gain
        if (!write(ENABLE, 0x01) || !write(ENABLE, 0x03))
            return false;
        delay(120);
        return true;
    }

    bool begin()
    {
        Wire1.begin((int)board::I2C_SDA, (int)board::I2C_SCL, settings::I2C_HZ);
        uint8_t id = 0;
        if (!read(ID, &id, 1))
        {
            Serial.println("APDS-9900: no answer on I2C");
            return false;
        }
        if (id != 0x29 && id != 0x20) // APDS-9900, APDS-9901
        {
            Serial.printf("APDS-9900: unexpected ID 0x%02x (another APDS part?)\n", id);
            return false;
        }
        return write(ENABLE, 0x01) && write(ATIME, ATIME_100MS) && applyGain();
    }

    bool read(Reading &out)
    {
        uint8_t raw[4];
        if (!read(CH0, raw, 4))
            return false;
        const uint16_t ch0 = raw[0] | (raw[1] << 8);
        const uint16_t ch1 = raw[2] | (raw[3] << 8);
        uint16_t value0 = ch0, value1 = ch1;
        bool full = ch0 >= FULL_SCALE * 95 / 100 || ch1 >= FULL_SCALE * 95 / 100;

        if ((highGain && full) || (!highGain && ch0 < 1500))
        {
            highGain = !highGain;
            if (!applyGain() || !read(CH0, raw, 4))
                return false;
            value0 = raw[0] | (raw[1] << 8);
            value1 = raw[2] | (raw[3] << 8);
            full = value0 >= FULL_SCALE * 95 / 100 || value1 >= FULL_SCALE * 95 / 100;
        }

        out.saturated = full;
        out.lux = logic::apdsLux(value0, value1, INTEGRATION_MS, highGain ? 16 : 1);
        return true;
    }
}
