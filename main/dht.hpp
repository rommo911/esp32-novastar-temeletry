// DHT22 (or DHT11) temperature and humidity on one pin.
#pragma once

namespace dht
{
    bool read(float &temperature, float &humidity); // not more often than every 2 s
}
