// Pure logic, no ESP-IDF: tested on the host (test/host/test_logic.cpp).
#pragma once
#include <cmath>
#include <cstdlib>
#include <cstddef>
#include <cstdlib>
#include <stdint.h>
#include <time.h>

namespace logic
{
    // APDS-9900 datasheet lux equation, open-air coefficients
    inline float apdsLux(float ch0, float ch1, float integrationMs, float gain)
    {
        const float iac1 = ch0 - 2.23f * ch1;
        const float iac2 = 0.7f * ch0 - 1.42f * ch1;
        const float iac = std::fmax(std::fmax(iac1, iac2), 0.0f);
        return iac * (0.48f * 52.0f) / (integrationMs * gain);
    }

    // Calibration: each lux range has one fixed brightness
    static constexpr int MAX_ROWS = 16;

    struct Row
    {
        float from, to; // lux, [from, to)
        int percent;
    };

    struct Profile
    {
        int count = 0;
        int hysteresisPct = 10; // lux must pass a range edge by this much
        int debounceS = 30;     // and stay there this long
        Row rows[MAX_ROWS] = {};
    };

    // rows start at 0 and join without gaps
    inline bool valid(const Profile &p)
    {
        if (p.count < 1 || p.count > MAX_ROWS || p.hysteresisPct < 0 || p.hysteresisPct > 50 ||
            p.debounceS < 0 || p.debounceS > 3600)
            return false;
        for (int i = 0; i < p.count; i++)
        {
            const Row &r = p.rows[i];
            const float expected = i == 0 ? 0.0f : p.rows[i - 1].to;
            if (!(r.from == expected) || !(r.to > r.from) || r.percent < 0 || r.percent > 100)
                return false;
        }
        return true;
    }

    inline int bandFor(const Profile &p, float lux)
    {
        int band = 0;
        while (band + 1 < p.count && lux >= p.rows[band + 1].from)
            band++;
        return band;
    }

    class Bands
    {
    public:
        void reset() { current = -1, direction = 0; }

        // returns the row in force; nowMs may wrap
        int update(const Profile &p, float lux, uint32_t nowMs)
        {
            if (current < 0 || current >= p.count)
            {
                direction = 0;
                return current = bandFor(p, lux);
            }
            const float margin = p.hysteresisPct / 100.0f;
            int target = current;
            if (lux >= p.rows[current].to * (1 + margin) || lux < p.rows[current].from * (1 - margin))
                target = bandFor(p, lux);
            const int towards = target > current ? 1 : target < current ? -1 : 0;
            if (towards != direction)
            {
                direction = towards;
                since = nowMs;
            }
            if (direction != 0 && nowMs - since >= (uint32_t)p.debounceS * 1000)
            {
                current = target;
                direction = 0;
            }
            return current;
        }

    private:
        int current = -1;
        int direction = 0;
        uint32_t since = 0;
    };

    // how much of a new light reading to take; 0 s takes it whole
    inline float smoothingWeight(float periodS, float smoothingS)
    {
        return smoothingS <= 0 ? 1.0f : 1.0f - std::exp(-periodS / smoothingS);
    }

    // moves from the level on screen to a new one in a straight line
    class Fade
    {
    public:
        static constexpr uint32_t AUTO = 0xFFFFFFFF; // one percent per second

        void reset() { aim = -1; }

        // the level to show now; shown < 0 means unknown, nowMs may wrap
        int update(int shown, int target, uint32_t nowMs, uint32_t durationMs)
        {
            if (shown < 0 || durationMs == 0)
            {
                reset();
                return target;
            }
            if (target != aim)
            {
                aim = target;
                from = shown;
                since = nowMs;
            }
            if (durationMs == AUTO)
                durationMs = (uint32_t)std::abs(target - from) * 1000;
            if (from == target || nowMs - since >= durationMs)
            {
                from = target; // arrived: stays so when the millisecond counter wraps
                return target;
            }
            return from + (int)std::lround((target - from) * ((float)(nowMs - since) / durationMs));
        }

    private:
        int aim = -1;
        int from = 0;
        uint32_t since = 0;
    };

    // follows a yes/no only once it has held for a while
    class Steady
    {
    public:
        explicit Steady(bool start) : value(start) {}

        bool update(bool now, uint32_t nowMs, uint32_t holdMs)
        {
            if (now == value)
                changing = false;
            else if (!changing)
                changing = true, since = nowMs;
            else if (nowMs - since >= holdMs)
                value = now, changing = false;
            return value;
        }

    private:
        bool value;
        bool changing = false;
        uint32_t since = 0;
    };

    struct SunDay
    {
        uint16_t rise, set; // minutes after 00:00 UTC
    };

    // same day of the year in other years: within a minute or two
    inline bool isDay(const SunDay (&table)[365], int64_t utcEpoch)
    {
        const time_t t = (time_t)utcEpoch;
        tm parts;
        gmtime_r(&t, &parts);
        const SunDay &day = table[parts.tm_yday < 365 ? parts.tm_yday : 364];
        const int minute = parts.tm_hour * 60 + parts.tm_min;
        return minute >= day.rise && minute < day.set;
    }

    // 5-byte DHT11/DHT22 frame
    inline bool dhtDecode(const uint8_t (&b)[5], bool dht22, float &temperature, float &humidity)
    {
        if ((uint8_t)(b[0] + b[1] + b[2] + b[3]) != b[4])
            return false;
        if (dht22)
        {
            humidity = ((b[0] << 8) | b[1]) / 10.0f;
            temperature = (((b[2] & 0x7F) << 8) | b[3]) / 10.0f;
            if (b[2] & 0x80)
                temperature = -temperature;
        }
        else
        {
            humidity = b[0] + b[1] / 10.0f;
            temperature = b[2] + (b[3] & 0x7F) / 10.0f;
            if (b[3] & 0x80)
                temperature = -temperature;
        }
        return humidity <= 100.0f && temperature > -45.0f && temperature < 85.0f;
    }

    // a fifth up or down, and at least 5 lux so that darkness stays quiet
    inline bool lightChanged(float now, float told)
    {
        const float step = told * 0.2f > 5.0f ? told * 0.2f : 5.0f;
        return now - told >= step || told - now >= step;
    }

    inline bool temperatureChanged(float now, float told) { return now - told >= 1.0f || told - now >= 1.0f; }

    // SHT3x checksum of one 16-bit word
    inline uint8_t shtCrc(const uint8_t *word)
    {
        uint8_t crc = 0xFF;
        for (int i = 0; i < 2; i++)
        {
            crc ^= word[i];
            for (int bit = 0; bit < 8; bit++)
                crc = crc & 0x80 ? (crc << 1) ^ 0x31 : crc << 1;
        }
        return crc;
    }

    // SHT3x answer: temperature, its checksum, humidity, its checksum
    inline bool shtDecode(const uint8_t (&b)[6], float &temperature, float &humidity)
    {
        if (shtCrc(b) != b[2] || shtCrc(b + 3) != b[5])
            return false;
        temperature = -45.0f + 175.0f * ((b[0] << 8) | b[1]) / 65535.0f;
        humidity = 100.0f * ((b[3] << 8) | b[4]) / 65535.0f;
        return true;
    }
}
