// Three lux-to-brightness profiles kept in NVS, one of them active. Numbered 1 to 3.
#pragma once
#include <ArduinoJson.h>
#include "logic.hpp"

namespace calibration
{
    static constexpr int PROFILES = 3;

    void begin();
    const logic::Profile &active();
    int activeNumber();
    const char *set(int number, JsonVariantConst message); // nullptr on success, else the reason
    bool activate(int number);
    void describe(int number, JsonDocument &out);
}
