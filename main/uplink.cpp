#include "uplink.hpp"
#include <ArduinoJson.h>
#include <WiFi.h>
#include <atomic>
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_sntp.h"
#include "mqtt_client.h"
#include "board.hpp"
#include "config.hpp"
#include "diag.hpp"
#include "link_watch.hpp"
#include "modem.hpp"
#include "path_choice.hpp"
#include "probe.hpp"
#include "rules.hpp"

namespace uplink
{
    static constexpr int MAX_COMMAND = 3000;

    static std::atomic<bool> simUp{false}, brokerUp{false}, paused{false}, subscribed{false};
    static esp_mqtt_client_handle_t client = nullptr;
    static QueueHandle_t commands, texts;
    static SemaphoreHandle_t clientLock; // the updater and the sim task both stop and start it
    static std::atomic<bool> onWifi{false}, deciding{false};
    static String commandTopic, statusTopic;

    static String topic(const char *leaf)
    {
        return config::get().topicPrefix + "/" + config::deviceId() + "/" + leaf;
    }

    // retained, so a server sees every unit that exists and whether it is online
    static String presence(bool online)
    {
        JsonDocument doc;
        doc["online"] = online;
        doc["id"] = config::deviceId();
        doc["name"] = config::get().name;
        doc["board"] = board::ID;
        doc["version"] = esp_app_get_description()->version;
        String json;
        serializeJson(doc, json);
        return json;
    }

    static void onMqtt(void *, esp_event_base_t, int32_t id, void *data)
    {
        const auto event = static_cast<esp_mqtt_event_handle_t>(data);
        if (id == MQTT_EVENT_CONNECTED)
        {
            const String online = presence(true);
            esp_mqtt_client_subscribe(client, commandTopic.c_str(), 1);
            esp_mqtt_client_enqueue(client, statusTopic.c_str(), online.c_str(), 0, 1, 1, true);
            brokerUp = true;
            diag::event("mqtt connected");
        }
        else if (id == MQTT_EVENT_SUBSCRIBED) // a broker may accept the login and still refuse the topic
        {
            subscribed = event->error_handle->error_type != MQTT_ERROR_TYPE_SUBSCRIBE_FAILED;
            if (!subscribed)
                diag::event("broker refused the command topic");
        }
        else if (id == MQTT_EVENT_DISCONNECTED)
        {
            if (brokerUp)
                diag::event("mqtt disconnected");
            brokerUp = subscribed = false;
        }
        else if (id == MQTT_EVENT_ERROR)
        {
            static uint32_t last = 0; // the client retries every few seconds
            const auto *e = event->error_handle;
            if (last == 0 || millis() - last > 300000)
            {
                last = millis();
                diag::event("mqtt error type %d, refused %d, tls 0x%x, socket %d", (int)e->error_type,
                            (int)e->connect_return_code, (unsigned)e->esp_tls_last_esp_err, e->esp_transport_sock_errno);
            }
        }
        else if (id == MQTT_EVENT_DATA)
        {
            if (event->retain || event->current_data_offset != 0)
                return; // a stored command must not run again at every reconnect
            const bool whole = event->data_len == event->total_data_len && event->data_len < MAX_COMMAND;
            char *command = whole ? strndup(event->data, event->data_len) : strdup("{"); // answered as invalid
            if (command && xQueueSend(commands, &command, 0) != pdTRUE)
                free(command);
        }
    }

    static bool startClient()
    {
        const config::Config &c = config::get();
        // the client keeps pointers to these, so they must outlive it
        static String offline, clientId;
        commandTopic = topic("cmd");
        statusTopic = topic("status");
        offline = presence(false);
        clientId = "station-" + config::deviceId();

        esp_mqtt_client_config_t mqtt = {};
        mqtt.broker.address.uri = c.mqttUri.c_str();
        mqtt.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
        mqtt.credentials.client_id = clientId.c_str();
        if (c.mqttUser.length() > 0)
            mqtt.credentials.username = c.mqttUser.c_str();
        if (c.mqttPass.length() > 0)
            mqtt.credentials.authentication.password = c.mqttPass.c_str();
        mqtt.session.last_will.topic = statusTopic.c_str();
        mqtt.session.last_will.msg = offline.c_str();
        mqtt.session.last_will.qos = 1;
        mqtt.session.last_will.retain = 1;
        mqtt.network.timeout_ms = 30000; // 2G is slow
        mqtt.buffer.size = MAX_COMMAND + 200;
        mqtt.buffer.out_size = 8192; // settings and log replies are long
        client = esp_mqtt_client_init(&mqtt);
        if (!client)
            return false;
        esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, onMqtt, nullptr);
        return esp_mqtt_client_start(client) == ESP_OK;
    }

    static void onIpLost(void *, esp_event_base_t, int32_t, void *)
    {
        simUp = false;
        diag::event("mobile data lost");
    }

    // queued as "sender\ntext"
    static void queueText(const char *sender, const char *text)
    {
        char *copy = strndup((String(sender) + "\n" + text).c_str(), 200);
        if (copy && xQueueSend(texts, &copy, 0) != pdTRUE)
            free(copy);
    }

    static bool choosesPath()
    {
        const config::Config &c = config::get();
        return c.useSim && c.preferWifi;
    }

    static esp_netif_t *wifiNetif() { return esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"); }

    // the old connection died with the old route: do not wait for it to time out
    static void reconnectMqtt()
    {
        xSemaphoreTake(clientLock, portMAX_DELAY);
        brokerUp = subscribed = false;
        if (client && !paused)
        {
            esp_mqtt_client_disconnect(client);
            esp_mqtt_client_reconnect(client);
        }
        xSemaphoreGive(clientLock);
    }

    static bool testWifi(PathChoice::Path path)
    {
        std::string host;
        long port;
        // to come back from mobile, Wi-Fi has to reach the broker itself
        if (path == PathChoice::Path::Mobile && rules::brokerEndpoint(config::get().mqttUri.c_str(), host, port))
            return probe::tcp(wifiNetif(), host.c_str(), port);
        return probe::internet(wifiNetif());
    }

    // Owns the modem: nothing else may talk to it.
    static void simTask(void *)
    {
        esp_event_handler_register(IP_EVENT, IP_EVENT_PPP_LOST_IP, onIpLost, nullptr);
        modem::onText(queueText);
        enum class Modem
        {
            Off,
            Standby, // registered, for calls and texts
            Data
        };
        const config::Config &c = config::get();
        PathChoice choice;
        choice.start(millis(), c.wifiSsid.length() > 0, c.mqttUri.length() > 0);
        PathChoice::Path path = choosesPath() ? PathChoice::Path::Deciding : PathChoice::Path::Mobile;
        Modem lastWanted = Modem::Off, running = Modem::Off; // what the modem was last set up for
        uint32_t lastAttempt = 0, retryAfter = 0;
        modem::shutdown(); // it may still be on from before a restart
        while (true)
        {
            if (choosesPath() && !paused)
            {
                const bool associated = WiFi.status() == WL_CONNECTED;
                choice.update(millis(), associated, brokerUp);
                if (choice.testDue(millis(), associated, simUp))
                {
                    const bool works = testWifi(choice.path());
                    choice.result(millis(), works);
                }
                if (choice.path() != path)
                {
                    // a client started by this change connects by itself
                    const bool running = client != nullptr;
                    path = choice.path();
                    onWifi = path == PathChoice::Path::Wifi;
                    deciding = false;
                    diag::event("internet over %s", onWifi ? "Wi-Fi" : "mobile data");
                    if (onWifi)
                    {
                        esp_netif_set_default_netif(wifiNetif());
                        esp_sntp_restart();
                        if (running)
                            reconnectMqtt();
                    }
                }
                if (onWifi && esp_netif_get_default_netif() != wifiNetif())
                    esp_netif_set_default_netif(wifiNetif());
            }

            // with Wi-Fi doing the work the modem is off, unless emergency texts are wanted
            const Modem wanted = path == PathChoice::Path::Mobile ? Modem::Data
                                 : c.smsPass.length() > 0         ? Modem::Standby
                                                                  : Modem::Off;
            const bool lost = running == Modem::Data && !simUp;
            if (wanted != lastWanted)
            {
                lastWanted = wanted;
                retryAfter = 0;
            }
            // while Wi-Fi is still being tried the modem waits: starting it would block the test
            if (!paused && path != PathChoice::Path::Deciding && (wanted != running || lost) &&
                millis() - lastAttempt >= retryAfter)
            {
                bool done = true;
                simUp = false; // whatever follows starts by ending the data session
                if (wanted == Modem::Off)
                {
                    modem::shutdown();
                    running = Modem::Off;
                    diag::event("modem off, Wi-Fi has the internet");
                }
                else
                {
                    done = modem::connect(wanted == Modem::Data);
                    running = done ? wanted : modem::registered() ? Modem::Standby : Modem::Off;
                    if (done && wanted == Modem::Data)
                    {
                        const bool started = client != nullptr;
                        simUp = true;
                        if (started)
                            reconnectMqtt();
                    }
                }
                lastAttempt = millis();
                // registered but no data: stay on for a while, texts still arrive.
                // As a mere standby, a missing SIM is not worth retrying often.
                retryAfter = done ? 0
                             : wanted == Modem::Standby ? 30 * 60 * 1000
                             : modem::registered()      ? 5 * 60 * 1000
                                                        : 60 * 1000;
            }
            modem::poll();
            vTaskDelay(pdMS_TO_TICKS(2000));
            // Only a dead mobile link restarts the modem. A broker outage restarts nothing.
            static LinkWatch watch;
            if (brokerUp || paused)
                watch.brokerUp();
            else if (simUp && !onWifi && watch.testDue(millis()))
            {
                const bool internet = modem::internetReachable();
                if (watch.result(millis(), internet))
                {
                    diag::event("no internet over mobile data, restarting the modem");
                    simUp = false; // seen as lost: the modem is set up again
                    retryAfter = 0;
                }
                else if (internet && mqttConfigured())
                    diag::event("internet works: the broker is unreachable, nothing is restarted");
            }
        }
    }

    void begin()
    {
        commands = xQueueCreate(4, sizeof(char *));
        texts = xQueueCreate(4, sizeof(char *));
        clientLock = xSemaphoreCreateMutex();
        deciding = choosesPath();
        esp_netif_init();
        esp_event_loop_create_default();
        if (config::get().useSim)
            xTaskCreatePinnedToCore(simTask, "sim", 8192, nullptr, 2, nullptr, 1);
    }

    bool connected()
    {
        const bool wifi = !config::get().useSim || onWifi;
        return wifi ? WiFi.status() == WL_CONNECTED : !deciding && simUp;
    }

    const char *internet()
    {
        if (!connected())
            return "none";
        return !config::get().useSim || onWifi ? "wifi" : "mobile";
    }

    bool mqttConfigured() { return config::get().mqttUri.length() > 0; }

    bool mqttReady()
    {
        static bool started = false;
        if (paused || !mqttConfigured() || !connected())
            return false;
        if (!started)
            started = startClient();
        if (!brokerUp)
            return false;
        return true;
    }

    bool publish(const char *leaf, const String &json)
    {
        // queued, so a stalled link never holds up brightness control
        return mqttReady() && esp_mqtt_client_enqueue(client, topic(leaf).c_str(), json.c_str(), 0, 1, 0, true) >= 0;
    }

    bool nextCommand(String &out)
    {
        mqttReady();
        char *command = nullptr;
        if (xQueueReceive(commands, &command, 0) != pdTRUE)
            return false;
        out = command;
        free(command);
        return true;
    }

    bool nextText(String &sender, String &out)
    {
        char *text = nullptr;
        if (xQueueReceive(texts, &text, 0) != pdTRUE)
            return false;
        const char *line = strchr(text, '\n');
        sender = String(text).substring(0, line ? line - text : 0);
        out = line ? line + 1 : text;
        free(text);
        return true;
    }

    bool textsWork() { return modem::textsWork(); }

    bool acceptingCommands() { return mqttReady() && subscribed; }

    void pause(bool on)
    {
        xSemaphoreTake(clientLock, portMAX_DELAY);
        if (paused != on)
        {
            paused = on;
            if (client && on)
            {
                esp_mqtt_client_stop(client);
                brokerUp = subscribed = false;
            }
            else if (client)
                esp_mqtt_client_start(client);
        }
        xSemaphoreGive(clientLock);
    }
}
