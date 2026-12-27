// Event log: printed to serial and kept in memory that survives a restart (not
// a power cut), readable over MQTT. Never pass it passwords, texts or numbers.
#pragma once
#include <ArduinoJson.h>

namespace diag
{
    void begin(); // logs why the chip restarted
    void event(const char *format, ...) __attribute__((format(printf, 1, 2)));
    void read(JsonArray lines); // oldest first
}
