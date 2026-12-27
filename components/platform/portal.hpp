// The device's web page: status, settings and clock.
#pragma once

namespace portal
{
    void begin();
    void handle(); // call often, from one task
    void hotspotStarted();
    void hotspotStopped();
}
