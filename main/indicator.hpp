// Status LED (NeoPixel, or one plain LED with blink patterns) and PWM buzzer.
#pragma once

namespace indicator
{
    enum class Status
    {
        Ok,       // green: sensor and H2 working
        Degraded, // yellow: running on a fallback
        NoScreen, // red: the H2 is not reachable
        NoWifi    // blue blink: no access point
    };

    void begin();
    void show(Status status);
    void beep(int count); // returns at once
    void tick();          // call every loop
}
