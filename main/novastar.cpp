#include "novastar.hpp"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <sys/time.h>
#include "esp_http_client.h"
#include "mbedtls/base64.h"
#include "esp_rom_md5.h"
#include "config.hpp"
#include "diag.hpp"

namespace novastar
{
    // Base64(hex(md5(timestamp + pId))), checked against NovaStar's example (tools/h2_brightness.py)
    static String sign(const String &timestamp)
    {
        const String text = timestamp + config::get().h2Pid;
        unsigned char digest[16];
        md5_context_t md5;
        esp_rom_md5_init(&md5);
        esp_rom_md5_update(&md5, text.c_str(), text.length());
        esp_rom_md5_final(digest, &md5);
        char hex[33];
        for (int i = 0; i < 16; i++)
            snprintf(hex + 2 * i, 3, "%02x", digest[i]);
        unsigned char encoded[48];
        size_t length = 0;
        mbedtls_base64_encode(encoded, sizeof(encoded), &length, reinterpret_cast<unsigned char *>(hex), 32);
        return String(reinterpret_cast<char *>(encoded));
    }

    static bool replied = false;
    bool answered() { return replied; }

    // lets ArduinoJson parse the reply as it arrives: screen details run to many
    // kilobytes, and one network read per byte takes seconds
    struct Body
    {
        esp_http_client_handle_t client;
        char data[512];
        int size = 0, next = 0;

        explicit Body(esp_http_client_handle_t c) : client(c) {}

        bool fill()
        {
            if (next < size)
                return true;
            next = 0;
            size = esp_http_client_read(client, data, sizeof(data));
            return size > 0;
        }
        int read() { return fill() ? (uint8_t)data[next++] : -1; }
        size_t readBytes(char *buffer, size_t length)
        {
            size_t n = 0;
            while (n < length && fill())
                buffer[n++] = data[next++];
            return n;
        }
    };

    // Signs and posts one request; true when the H2 reports success. "answer" keeps only "wanted".
    static bool post(const char *endpoint, JsonDocument &request, JsonDocument &answer, JsonDocument &wanted)
    {
        timeval now;
        gettimeofday(&now, nullptr);
        const String timestamp = String((unsigned long long)now.tv_sec * 1000 + now.tv_usec / 1000);
        const config::Config &c = config::get();
        request["body"]["screenId"] = c.h2Screen;
        request["body"]["deviceId"] = c.h2Device;
        request["sign"] = sign(timestamp);
        request["pId"] = c.h2Pid;
        request["timeStamp"] = timestamp;
        String payload;
        serializeJson(request, payload);

        const String url = String("http://") + c.h2Host + ":" + c.h2Port + "/open/api/screen/" + endpoint;
        esp_http_client_config_t config = {};
        config.url = url.c_str();
        config.method = HTTP_METHOD_POST;
        config.timeout_ms = 3000;
        esp_http_client_handle_t client = esp_http_client_init(&config);
        if (!client)
            return false;
        esp_http_client_set_header(client, "Content-Type", "application/json");

        wanted["status"] = true;
        wanted["msg"] = true;
        int status = -1;
        bool parsed = false;
        const uint32_t start = millis();
        if (esp_http_client_open(client, payload.length()) == ESP_OK &&
            esp_http_client_write(client, payload.c_str(), payload.length()) == (int)payload.length())
        {
            esp_http_client_fetch_headers(client);
            status = esp_http_client_get_status_code(client);
            Body body{client};
            parsed = !deserializeJson(answer, body, DeserializationOption::Filter(wanted));
        }
        esp_http_client_cleanup(client);

        const bool ok = status == 200 && parsed && !answer["status"].isNull() && answer["status"].as<String>() == "0";
        const unsigned long took = millis() - start;
        replied = status > 0;
        static int failures = 0; // an absent H2 is retried for ever: log the first and every 20th
        if (!ok && failures++ % 20 == 0)
            diag::event("H2 %s failed: HTTP %d after %lu ms %s", endpoint, status, took, answer["msg"] | "");
        else if (ok && (took > 1500 || failures > 0))
            diag::event("H2 %s ok after %lu ms", endpoint, took);
        if (ok)
            failures = 0;
        return ok;
    }

    bool setBrightness(int percent)
    {
        JsonDocument request, answer, wanted;
        request["body"]["brightness"] = percent;
        return post("writeBrightness", request, answer, wanted);
    }

    bool readBrightness(int &percent, int &screenPercent)
    {
        JsonDocument request, answer, wanted;
        wanted["body"]["brightness"] = true;
        wanted["body"]["screenBrightness"] = true; // undocumented; reported until tested on a real H2
        if (!post("readDetail", request, answer, wanted) || !answer["body"]["brightness"].is<int>())
            return false;
        percent = answer["body"]["brightness"];
        screenPercent = answer["body"]["screenBrightness"] | -1;
        return true;
    }
}
