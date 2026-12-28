// Which way to the internet: the screen's Wi-Fi when it works, mobile data when
// it does not. Pure logic; uplink does the testing and switching.
#pragma once
#include <stdint.h>

class PathChoice
{
public:
    enum class Path
    {
        Deciding,
        Wifi,
        Mobile
    };

    static constexpr uint32_t BOOT_MS = 20000;            // to join Wi-Fi at start
    static constexpr uint32_t LOST_MS = 30000;            // Wi-Fi gone this long: leave it
    static constexpr uint32_t SILENT_MS = 2 * 60 * 1000;  // broker silent: test Wi-Fi
    static constexpr uint32_t CONFIRM_MS = 30000;         // between repeated tests
    static constexpr uint32_t RETEST_MS = 2 * 60 * 1000;  // is Wi-Fi back?
    static constexpr uint32_t BROKER_MS = 5 * 60 * 1000;  // no broker over Wi-Fi: try mobile
    static constexpr uint32_t HOLD_MS = 30 * 60 * 1000;   // then stay away this long

    void start(uint32_t now, bool hasWifi, bool hasBroker)
    {
        startedAt = now;
        wifiConfigured = hasWifi;
        brokerConfigured = hasBroker;
    }

    Path path() const { return current; }

    Path update(uint32_t now, bool associated, bool brokerUp)
    {
        if (current == Path::Deciding)
        {
            if (!wifiConfigured || (now - startedAt >= BOOT_MS && !associated) || now - startedAt >= 3 * BOOT_MS)
                enter(Path::Mobile, now);
        }
        else if (current == Path::Wifi)
        {
            if (associated)
                lost = false;
            else if (!lost)
                lost = true, lostAt = now;
            if (brokerUp)
                down = false, failures = 0;
            else if (!down)
                down = true, downSince = now;

            if (lost && now - lostAt >= LOST_MS)
                enter(Path::Mobile, now);
            else if (brokerConfigured && down && now - downSince >= BROKER_MS)
            {
                enter(Path::Mobile, now); // Wi-Fi may be blocking the broker
                held = true, heldAt = now;
            }
        }
        return current;
    }

    bool testDue(uint32_t now, bool associated, bool mobileUp) const
    {
        if (!associated)
            return false;
        const uint32_t since = now - testedAt;
        switch (current)
        {
        case Path::Deciding:
            return !tested || since >= 5000;
        case Path::Wifi:
            return down && now - downSince >= SILENT_MS && (!tested || since >= (failures ? CONFIRM_MS : RETEST_MS));
        default:
            // the hold only makes sense while mobile data is there to stay on
            return !(held && mobileUp && now - heldAt < HOLD_MS) && (!tested || since >= (passes ? CONFIRM_MS : RETEST_MS));
        }
    }

    void result(uint32_t now, bool works)
    {
        tested = true;
        testedAt = now;
        if (current == Path::Mobile)
        {
            passes = works ? passes + 1 : 0;
            if (passes >= 3)
                enter(Path::Wifi, now);
        }
        else if (works)
        {
            failures = 0;
            if (current == Path::Deciding)
                enter(Path::Wifi, now);
        }
        else if (++failures >= 2)
            enter(Path::Mobile, now);
    }

private:
    void enter(Path next, uint32_t now)
    {
        // on mobile, the first look back at Wi-Fi waits a full period
        tested = next == Path::Mobile;
        testedAt = now;
        failures = passes = 0;
        down = lost = false;
        current = next;
    }

    Path current = Path::Deciding;
    bool wifiConfigured = false, brokerConfigured = false;
    bool tested = false, down = false, lost = false, held = false;
    uint32_t startedAt = 0, testedAt = 0, downSince = 0, lostAt = 0, heldAt = 0;
    int failures = 0, passes = 0;
};
