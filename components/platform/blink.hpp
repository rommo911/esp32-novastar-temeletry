// Status patterns for a board with one plain LED: no colour, so each state has
// its own rhythm. Pure logic; returns the brightness, 0 to peak.
#pragma once
#include <stdint.h>

namespace blink
{
    enum class Pattern
    {
        Breathe, // slow fade up and down: all well
        Double,  // two short flashes every 2 s: running on a fallback
        Fast,    // 5 a second: the screen player is unreachable
        Slow     // once a second: no Wi-Fi
    };

    inline uint8_t level(Pattern pattern, uint32_t ms, uint8_t peak)
    {
        switch (pattern)
        {
        case Pattern::Breathe:
        {
            const uint32_t t = ms % 4000, up = t < 2000 ? t : 4000 - t;
            return (uint8_t)(peak * (uint64_t)up * up / 4000000); // squared: looks even
        }
        case Pattern::Double:
        {
            const uint32_t t = ms % 2000;
            return t < 100 || (t >= 250 && t < 350) ? peak : 0;
        }
        case Pattern::Fast:
            return ms % 200 < 100 ? peak : 0;
        default:
            return ms % 1000 < 500 ? peak : 0;
        }
    }
}
