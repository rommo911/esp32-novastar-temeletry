// Firmware updates from the GitHub releases of the configured repository, and
// rollback of a new image that cannot get back online.
#pragma once

namespace updater
{
    void begin(bool netProven(void)); // netProven: the new image can be reached again
    void tick();                      // call often
    void request();                   // check now
    bool idle();                      // no download, and the running image is accepted
    const char *result();             // outcome of the last check
}
