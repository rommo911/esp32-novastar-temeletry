// SHT30/31/35 temperature and humidity on the shared I2C bus.
#pragma once

namespace sht3x
{
    bool read(float &temperature, float &humidity);
}
