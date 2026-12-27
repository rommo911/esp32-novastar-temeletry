// APDS-9900 ambient light sensor (CJMCU-9900 module), I2C address 0x39.
#pragma once

namespace apds9900
{
    struct Reading
    {
        float lux;      // before settings::SENSOR_WINDOW_FACTOR
        bool saturated; // brighter than the sensor can measure
    };

    bool begin();
    bool read(Reading &out);
}
