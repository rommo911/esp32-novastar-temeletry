#include "dht.hpp"
#include <Arduino.h>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "logic.hpp"
#include "board.hpp"
#include "config.hpp"

namespace dht
{
    static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

    // microseconds spent at this level, or -1 after 100 us
    static int IRAM_ATTR wait(int level)
    {
        const uint32_t start = micros();
        while (gpio_get_level(board::DHT) == level)
            if (micros() - start > 100)
                return -1;
        return micros() - start;
    }

    bool read(float &temperature, float &humidity)
    {
        uint8_t frame[5] = {};
        // open drain: writing 1 releases the line to the pull-up
        static bool configured = false;
        if (!configured)
        {
            pinMode(board::DHT, OUTPUT_OPEN_DRAIN | PULLUP);
            gpio_set_direction(board::DHT, GPIO_MODE_INPUT_OUTPUT_OD);
            configured = true;
        }
        gpio_set_level(board::DHT, 0);
        delay(config::get().dht22 ? 2 : 20);

        bool ok = true;
        portENTER_CRITICAL(&lock); // about 5 ms
        gpio_set_level(board::DHT, 1);
        delayMicroseconds(10);
        ok = wait(HIGH) >= 0 && wait(LOW) >= 0 && wait(HIGH) >= 0;
        for (int i = 0; ok && i < 40; i++)
        {
            const int low = wait(LOW);
            const int high = wait(HIGH);
            ok = low >= 0 && high >= 0;
            frame[i / 8] = (frame[i / 8] << 1) | (high > low ? 1 : 0);
        }
        portEXIT_CRITICAL(&lock);

        return ok && logic::dhtDecode(frame, config::get().dht22, temperature, humidity);
    }
}
