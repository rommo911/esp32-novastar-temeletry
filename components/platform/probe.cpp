#include "probe.hpp"
#include "lwip/netdb.h"
#include "lwip/sockets.h"

namespace probe
{
    bool tcp(esp_netif_t *netif, const char *host, uint16_t port)
    {
        ifreq through = {};
        if (!netif || esp_netif_get_netif_impl_name(netif, through.ifr_name) != ESP_OK)
            return false;
        addrinfo hints = {}, *found = nullptr;
        hints.ai_family = AF_INET;
        if (getaddrinfo(host, nullptr, &hints, &found) != 0 || !found)
            return false;
        sockaddr_in to = *reinterpret_cast<sockaddr_in *>(found->ai_addr);
        to.sin_port = htons(port);
        freeaddrinfo(found);

        const int s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s < 0)
            return false;
        bool connected = false;
        if (setsockopt(s, SOL_SOCKET, SO_BINDTODEVICE, &through, sizeof(through)) == 0 &&
            fcntl(s, F_SETFL, O_NONBLOCK) == 0)
        {
            if (connect(s, reinterpret_cast<sockaddr *>(&to), sizeof(to)) == 0)
                connected = true;
            else if (errno == EINPROGRESS)
            {
                fd_set writable;
                FD_ZERO(&writable);
                FD_SET(s, &writable);
                timeval limit = {8, 0}; // 2G is slow
                int error = -1;
                socklen_t length = sizeof(error);
                connected = select(s + 1, nullptr, &writable, nullptr, &limit) == 1 &&
                            getsockopt(s, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error == 0;
            }
        }
        close(s);
        return connected;
    }

    bool internet(esp_netif_t *netif)
    {
        return tcp(netif, "8.8.8.8", 53) || tcp(netif, "1.1.1.1", 443) || tcp(netif, "9.9.9.9", 443);
    }
}
