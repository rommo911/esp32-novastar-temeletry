// Input checks and version comparison, free of hardware so they can be host-tested.
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <string>
#include <vector>

namespace rules
{
    inline bool parseNumber(const char *text, long min, long max, long &out)
    {
        char *end = nullptr;
        const long value = strtol(text, &end, 10);
        if (end == text || *end != '\0' || value < min || value > max)
            return false;
        out = value;
        return true;
    }

    // printable, within length; an empty value passes only when min is 0 or it means "none"
    inline bool validText(const char *text, int min, int max)
    {
        const int length = strlen(text);
        if (length == 0)
            return min != 1;
        for (const char *p = text; *p; p++)
            if ((unsigned char)*p < 0x20 || *p == 0x7F)
                return false;
        return length >= min && length <= max;
    }

    static constexpr const char *LETTERS_DIGITS = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

    // every character is a letter, a digit or one of "extra"
    inline bool only(const char *text, size_t length, const char *extra)
    {
        for (size_t i = 0; i < length; i++)
            if (!text[i] || (!strchr(LETTERS_DIGITS, text[i]) && !strchr(extra, text[i])))
                return false;
        return true;
    }

    // a host name or an IPv4 address
    inline bool validHost(const char *host, size_t length)
    {
        if (length == 0 || length > 253 || !only(host, length, ".-"))
            return false;
        bool numeric = true;
        size_t label = 0;
        for (size_t i = 0; i < length; i++)
        {
            const char c = host[i];
            if (c == '.')
            {
                if (label == 0 || host[i - 1] == '-')
                    return false;
                label = 0;
                continue;
            }
            if ((c == '-' && label == 0) || ++label > 63)
                return false;
            numeric = numeric && c >= '0' && c <= '9';
        }
        if (label == 0 || host[length - 1] == '-')
            return false;
        if (!numeric)
            return true;
        // digits and dots only must be a real address: four parts, each 0 to 255
        int parts = 0, value = 0;
        for (size_t i = 0; i <= length; i++)
        {
            if (i == length || host[i] == '.')
            {
                parts++;
                value = 0;
            }
            else if ((value = value * 10 + host[i] - '0') > 255)
                return false;
        }
        return parts == 4;
    }

    inline bool validHost(const char *host) { return validHost(host, strlen(host)); }

    // "owner/name" as GitHub allows them, or empty to disable
    inline bool validRepo(const char *text)
    {
        if (*text == '\0')
            return true;
        const char *slash = strchr(text, '/');
        if (!slash)
            return false;
        const size_t owner = slash - text, name = strlen(slash + 1);
        if (owner < 1 || owner > 39 || !only(text, owner, "-") || text[0] == '-' || slash[-1] == '-')
            return false;
        return name >= 1 && name <= 100 && only(slash + 1, name, "-_.") && strcmp(slash + 1, ".") != 0 &&
               strcmp(slash + 1, "..") != 0;
    }

    // mqtt://host[:port] or mqtts://host[:port], or empty
    inline bool validBroker(const char *uri)
    {
        if (*uri == '\0')
            return true;
        const char *host = strncmp(uri, "mqtts://", 8) == 0 ? uri + 8 : strncmp(uri, "mqtt://", 7) == 0 ? uri + 7 : nullptr;
        if (!host)
            return false;
        const char *colon = strchr(host, ':');
        if (!colon)
            return validHost(host);
        long port;
        return validHost(host, colon - host) && colon[1] >= '0' && colon[1] <= '9' && parseNumber(colon + 1, 1, 65535, port);
    }

    // host and port of a broker address that passed validBroker
    inline bool brokerEndpoint(const char *uri, std::string &host, long &port)
    {
        const bool tls = strncmp(uri, "mqtts://", 8) == 0;
        if (!*uri || !validBroker(uri))
            return false;
        const char *from = uri + (tls ? 8 : 7);
        const char *colon = strchr(from, ':');
        host = colon ? std::string(from, colon - from) : std::string(from);
        port = tls ? 8883 : 1883;
        return !colon || parseNumber(colon + 1, 1, 65535, port);
    }

    inline bool validApn(const char *apn) { return only(apn, strlen(apn), ".-_"); }

    inline bool validPin(const char *pin)
    {
        const size_t length = strlen(pin);
        return length == 0 || (length >= 4 && length <= 8 && strspn(pin, "0123456789") == length);
    }

    // an MQTT topic prefix we can publish under
    inline bool validTopic(const char *prefix)
    {
        const size_t length = strlen(prefix);
        return length > 0 && prefix[0] != '/' && prefix[length - 1] != '/' && !strpbrk(prefix, "#+ ");
    }

    enum class Text
    {
        Other,         // not meant for us, such as an operator's balance notice
        WrongPassword, // shaped like a command, but the password does not match
        Level,         // "<password> 40"
        Auto           // "<password> auto"
    };

    // the emergency SMS command
    inline Text parseText(const char *text, const char *password, long &level)
    {
        char first[32], second[8], more[2];
        if (sscanf(text, " %31s %7s %1s", first, second, more) != 2)
            return Text::Other;
        const bool automatic = strlen(second) == 4 && strchr("aA", second[0]) && strchr("uU", second[1]) &&
                               strchr("tT", second[2]) && strchr("oO", second[3]); // phones like capitals
        if (!automatic && !parseNumber(second, 0, 100, level))
            return Text::Other;
        if (*password == '\0' || strcmp(first, password) != 0)
            return Text::WrongPassword;
        return automatic ? Text::Auto : Text::Level;
    }

    struct StoredText
    {
        int index; // place in the SIM's memory
        std::string sender;
        std::string body; // first line
    };

    // the reply to AT+CMGL in text mode
    inline std::vector<StoredText> parseTextList(const std::string &reply)
    {
        std::vector<StoredText> texts;
        bool wantBody = false;
        for (size_t at = 0; at < reply.size();)
        {
            size_t end = reply.find('\n', at);
            if (end == std::string::npos)
                end = reply.size();
            std::string line = reply.substr(at, end - at);
            at = end + 1;
            while (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.rfind("+CMGL: ", 0) == 0)
            {
                // +CMGL: <index>,"<status>","<sender>",...
                size_t from = line.find("\",\"");
                std::string sender;
                if (from != std::string::npos)
                    sender = line.substr(from + 3, line.find('"', from + 3) - from - 3);
                texts.push_back({atoi(line.c_str() + 7), sender, ""});
                wantBody = true;
            }
            else if (wantBody)
            {
                texts.back().body = line;
                wantBody = false;
            }
        }
        return texts;
    }

    // a reply to AT+CLCC listing a call that came in: "+CLCC: <n>,1,..."
    inline bool incomingCall(const std::string &reply)
    {
        for (size_t at = reply.find("+CLCC: "); at != std::string::npos; at = reply.find("+CLCC: ", at + 1))
        {
            const size_t comma = reply.find(',', at);
            if (comma != std::string::npos && reply.compare(comma + 1, 2, "1,") == 0)
                return true;
        }
        return false;
    }

    inline bool parseVersion(const char *text, int (&v)[3])
    {
        if (*text == 'v')
            text++;
        // nothing may follow: "v1.0.0-5-gabc" is a developer's build, not v1.0.0
        int used = 0;
        return sscanf(text, "%d.%d.%d%n", &v[0], &v[1], &v[2], &used) == 3 && text[used] == '\0';
    }

    // true only if both are versions and the candidate is higher
    inline bool newerVersion(const char *candidate, const char *current)
    {
        int a[3], b[3];
        if (!parseVersion(candidate, a) || !parseVersion(current, b))
            return false;
        for (int i = 0; i < 3; i++)
            if (a[i] != b[i])
                return a[i] > b[i];
        return false;
    }
}
