// NovaStar H series OpenAPI client (unencrypted mode).
#pragma once

namespace novastar
{
    bool answered(); // the last request got a reply
    bool setBrightness(int percent); // true when the H2 reports success
    bool readBrightness(int &percent, int &screenPercent); // what the H2 says; -1 if absent
}
