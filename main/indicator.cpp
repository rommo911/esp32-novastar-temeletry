#include "indicator.hpp"
#include <Arduino.h>
#include "blink.hpp"
#include "board.hpp"
#include "config.hpp"
#include "settings.hpp"

namespace indicator
{
    static int beepsLeft = 0;
    static bool sounding = false;
    static uint32_t nextEdge = 0;
    static Status current = Status::NoWifi;
    static int shown = -1; // status and blink phase on the LEDs

    // WS2812 timing at 10 MHz; every pixel gets the same colour
    static void fill(int pin, int count, bool redFirst, uint8_t r, uint8_t g, uint8_t b)
    {
        static rmt_data_t data[16 * 24];
        const uint8_t bytes[3] = {redFirst ? r : g, redFirst ? g : r, b};
        int n = 0;
        for (int pixel = 0; pixel < count && pixel < 16; pixel++)
            for (const uint8_t byte : bytes)
                for (int bit = 7; bit >= 0; bit--)
                {
                    const bool one = byte & (1 << bit);
                    data[n].level0 = 1;
                    data[n].duration0 = one ? 8 : 4;
                    data[n].level1 = 0;
                    data[n].duration1 = one ? 4 : 8;
                    n++;
                }
        rmtWrite(pin, data, n, RMT_WAIT_FOR_EVER);
    }

    static void fill(uint8_t r, uint8_t g, uint8_t b)
    {
        fill(board::LED, board::LED_COUNT, board::LED_RGB_ORDER, r, g, b);
        if (board::STRIP >= 0)
            fill(board::STRIP, board::STRIP_COUNT, false, r, g, b);
    }

    static void draw()
    {
        if (board::PLAIN_LED)
        {
            const auto pattern = current == Status::Ok         ? blink::Pattern::Breathe
                                 : current == Status::Degraded ? blink::Pattern::Double
                                 : current == Status::NoScreen ? blink::Pattern::Fast
                                                               : blink::Pattern::Slow;
            const int duty = blink::level(pattern, millis(), settings::PLAIN_LED_LEVEL);
            if (duty != shown)
                ledcWrite(board::LED, shown = duty);
            return;
        }
        const bool lit = current != Status::NoWifi || (millis() / 500) % 2 == 0;
        const int key = (int)current * 2 + lit;
        if (key == shown)
            return;
        shown = key;
        const uint8_t level = settings::LED_LEVEL;
        switch (current)
        {
        case Status::Ok:
            fill(0, level, 0);
            break;
        case Status::Degraded:
            fill(level, level / 2, 0);
            break;
        case Status::NoScreen:
            fill(level, 0, 0);
            break;
        case Status::NoWifi:
            fill(0, 0, lit ? level : 0);
            break;
        }
    }

    void begin()
    {
        if (board::PLAIN_LED)
            ledcAttach(board::LED, 1000, 8);
        else
            rmtInit(board::LED, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 10000000);
        if (board::STRIP >= 0)
            rmtInit(board::STRIP, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 10000000);
        if (board::BUZZER != GPIO_NUM_NC)
        {
            ledcAttach(board::BUZZER, settings::BUZZER_HZ, 10);
            ledcWrite(board::BUZZER, 0);
        }
        draw();
    }

    void show(Status status) { current = status; }

    void beep(int count)
    {
        if (board::BUZZER != GPIO_NUM_NC && config::get().buzzer && beepsLeft == 0)
        {
            beepsLeft = count;
            nextEdge = millis();
        }
    }

    void tick()
    {
        draw();
        if (beepsLeft == 0 || (int32_t)(millis() - nextEdge) < 0)
            return;
        sounding = !sounding;
        ledcWrite(board::BUZZER, sounding ? 512 : 0);
        nextEdge = millis() + 150;
        if (!sounding)
            beepsLeft--;
    }
}
