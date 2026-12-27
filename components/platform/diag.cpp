#include "diag.hpp"
#include <Arduino.h>
#include <time.h>
#include "esp_attr.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"

namespace diag
{
    static constexpr int LINES = 60, WIDTH = 96;
    static constexpr uint32_t MAGIC = 0x10C5B001;

    static RTC_NOINIT_ATTR char ring[LINES][WIDTH];
    static RTC_NOINIT_ATTR uint32_t written, magic;
    static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

    void event(const char *format, ...)
    {
        char line[WIDTH];
        const time_t now = time(nullptr);
        tm parts;
        localtime_r(&now, &parts);
        // the wall time once it is known, and always the uptime
        size_t used = parts.tm_year > 120 ? strftime(line, sizeof(line), "%d %H:%M:%S ", &parts) : 0;
        used += snprintf(line + used, sizeof(line) - used, "+%lus ", (unsigned long)(millis() / 1000));
        va_list args;
        va_start(args, format);
        vsnprintf(line + used, sizeof(line) - used, format, args);
        va_end(args);
        Serial.println(line);
        portENTER_CRITICAL(&lock);
        memcpy(ring[written++ % LINES], line, WIDTH);
        portEXIT_CRITICAL(&lock);
    }

    void begin()
    {
        if (magic != MAGIC) // power was off: the memory holds noise
        {
            written = 0;
            magic = MAGIC;
        }
        static const char *const reasons[] = {"unknown", "power on", "reset pin", "software", "crash", "interrupt watchdog",
                                              "task watchdog", "watchdog", "deep sleep", "brownout", "sdio", "usb"};
        const int reason = esp_reset_reason();
        event("boot: %s, free heap %lu", reason < 12 ? reasons[reason] : "other", (unsigned long)esp_get_free_heap_size());
    }

    void read(JsonArray out)
    {
        const uint32_t end = written;
        for (uint32_t i = end > LINES ? end - LINES : 0; i < end; i++)
        {
            char line[WIDTH];
            portENTER_CRITICAL(&lock);
            memcpy(line, ring[i % LINES], WIDTH);
            portEXIT_CRITICAL(&lock);
            line[WIDTH - 1] = 0;
            out.add(line);
        }
    }
}
