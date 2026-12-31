#include "probe.hpp"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include <string.h>
#include <initializer_list>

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

    // one A record question, sent to the interface's own server
    static bool answers(const ifreq &through, uint32_t server, const char *query, size_t length)
    {
        const int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s < 0)
            return false;
        sockaddr_in to = {};
        to.sin_family = AF_INET;
        to.sin_port = htons(53);
        to.sin_addr.s_addr = server;
        timeval limit = {5, 0};
        uint8_t reply[64]; // the header is enough
        const bool ok =
            setsockopt(s, SOL_SOCKET, SO_BINDTODEVICE, &through, sizeof(through)) == 0 &&
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit)) == 0 &&
            connect(s, reinterpret_cast<sockaddr *>(&to), sizeof(to)) == 0 &&
            send(s, query, length, 0) == (int)length &&
            recv(s, reply, sizeof(reply), 0) >= 12 &&
            memcmp(reply, query, 2) == 0 && (reply[2] & 0x80) && (reply[3] & 0x0F) == 0 && (reply[6] | reply[7]);
        close(s);
        return ok;
    }

    bool names(esp_netif_t *netif)
    {
        ifreq through = {};
        if (!netif || esp_netif_get_netif_impl_name(netif, through.ifr_name) != ESP_OK)
            return false;
        // id, "recursion desired", one question: google.com, A, IN
        static const char query[] = "\x57\x53\x01\x00\x00\x01\x00\x00\x00\x00\x00\x00"
                                    "\x06google\x03" "com\x00\x00\x01\x00\x01";
        for (auto type : {ESP_NETIF_DNS_MAIN, ESP_NETIF_DNS_BACKUP})
        {
            esp_netif_dns_info_t dns = {};
            if (esp_netif_get_dns_info(netif, type, &dns) == ESP_OK && dns.ip.u_addr.ip4.addr != 0 &&
                answers(through, dns.ip.u_addr.ip4.addr, query, sizeof(query) - 1))
                return true;
        }
        return false;
    }

    bool internet(esp_netif_t *netif)
    {
        return tcp(netif, "8.8.8.8", 53) || tcp(netif, "1.1.1.1", 443) || tcp(netif, "9.9.9.9", 443);
    }
}
