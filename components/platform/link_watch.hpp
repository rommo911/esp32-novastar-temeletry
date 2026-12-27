// What to do while the broker cannot be reached: a broker outage must not
// restart anything, a dead mobile link must restart the modem.
#pragma once
#include <stdint.h>

class LinkWatch
{
public:
    static constexpr uint32_t QUIET_MS = 2 * 60 * 1000;   // broker silent this long: test the internet
    static constexpr uint32_t CONFIRM_MS = 30 * 1000;     // a failed test is repeated once
    static constexpr uint32_t LONGEST_MS = 30 * 60 * 1000; // between restarts that did not help

    void brokerUp() // all is well
    {
        down = tested = false;
        failures = restarts = 0;
    }

    // call while the broker is not reachable; true when the internet should be tested
    bool testDue(uint32_t now)
    {
        if (!down)
        {
            down = true;
            downSince = now;
        }
        return now - downSince >= QUIET_MS && (!tested || now - testedAt >= (failures ? CONFIRM_MS : QUIET_MS));
    }

    // the result of that test; true when the modem should be restarted
    bool result(uint32_t now, bool internet)
    {
        tested = true;
        testedAt = now;
        if (internet)
        {
            failures = restarts = 0;
            return false;
        }
        // with no data plan or coverage, restarts grow further apart: 0, 5, 10, 20, 30 min
        uint32_t wait = restarts ? (5u * 60 * 1000) << (restarts > 4 ? 3 : restarts - 1) : 0;
        if (wait > LONGEST_MS)
            wait = LONGEST_MS;
        if (++failures < 2 || (restarts && now - restartedAt < wait))
            return false;
        restarts++;
        restartedAt = now;
        failures = 0;
        down = tested = false;
        return true;
    }

private:
    bool down = false, tested = false;
    uint32_t downSince = 0, testedAt = 0, restartedAt = 0;
    int failures = 0, restarts = 0;
};
