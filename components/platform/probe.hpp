// Reachability tests that must leave through one particular interface.
#pragma once
#include <stdint.h>
#include "esp_netif.h"

namespace probe
{
    bool tcp(esp_netif_t *through, const char *host, uint16_t port); // may take 8 s
    bool internet(esp_netif_t *through);                            // well-known addresses
    bool names(esp_netif_t *through); // its DNS server answers; nothing cached; may take 10 s
}
