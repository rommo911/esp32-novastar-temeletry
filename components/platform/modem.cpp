#include "modem.hpp"
#include <Arduino.h>
#include <Preferences.h>
#include <memory>
#include <string>
#include "cxx_include/esp_modem_api.hpp"
#include "esp_modem_config.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_ppp.h"
#include "esp_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "board.hpp"
#include "config.hpp"
#include "diag.hpp"
#include "rules.hpp"

using esp_modem::command_result;

namespace modem
{
    static constexpr EventBits_t GOT_IP = BIT0;

    static std::shared_ptr<esp_modem::DTE> dte;
    static std::unique_ptr<esp_modem::DCE> dce;
    static esp_netif_t *netif = nullptr;
    static EventGroupHandle_t events = nullptr;
    static TextHandler textHandler = nullptr;
    static bool isRegistered = false, commandsWork = false, listsTexts = false;
    static bool multiplexFailed = false; // then plain PPP until restart

    void onText(TextHandler handler) { textHandler = handler; }
    bool registered() { return isRegistered; }
    bool textsWork() { return commandsWork && listsTexts; }

    // sends a command and returns the whole reply, or nothing if it failed
    static std::string ask(const std::string &command, uint32_t timeoutMs = 3000)
    {
        std::string reply;
        dce->command(command + "\r", [&reply](uint8_t *data, size_t length) {
            const std::string received(reinterpret_cast<char *>(data), length);
            if (received.size() >= 6 && received.compare(received.size() - 6, 6, "\r\nOK\r\n") == 0)
            {
                reply = received;
                return command_result::OK;
            }
            const bool failed = received.find("\r\nERROR\r\n") != std::string::npos ||
                                received.find("+CMS ERROR") != std::string::npos ||
                                received.find("+CME ERROR") != std::string::npos;
            return failed ? command_result::FAIL : command_result::TIMEOUT;
        }, timeoutMs);
        return reply;
    }

    // A text is deleted before it is acted on, so it can never run twice.
    // With the feature off the SIM's texts are left alone.
    static void readTexts()
    {
        if (config::get().smsPass.length() == 0)
            return;
        const std::string list = ask("AT+CMGL=\"ALL\"", 10000);
        static int working = -1;
        listsTexts = !list.empty();
        if (working != listsTexts)
            diag::event("modem %s texts", (working = listsTexts) ? "lists" : "does not list");
        for (const rules::StoredText &text : rules::parseTextList(list))
            if (!ask("AT+CMGD=" + std::to_string(text.index), 10000).empty() && textHandler)
                textHandler(text.sender.c_str(), text.body.c_str());
    }

    void poll()
    {
        static uint32_t lastTexts = 0;
        if (!commandsWork)
            return;
        // an incoming call can stall the data link, above all on 2G
        if (rules::incomingCall(ask("AT+CLCC")))
        {
            const bool hungUp = !ask("AT+CHUP").empty() || !ask("ATH").empty();
            diag::event(hungUp ? "incoming call rejected" : "incoming call: the modem refused to hang up");
        }
        if (millis() - lastTexts >= 10000)
        {
            lastTexts = millis();
            readTexts();
        }
    }

    static void onIp(void *, esp_event_base_t, int32_t, void *)
    {
        xEventGroupSetBits(events, GOT_IP);
    }

    // a TCP connection that must leave through the modem, never through Wi-Fi
    static bool reaches(const char *address, uint16_t port, const ifreq &through)
    {
        const int s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s < 0)
            return false;
        bool connected = false;
        sockaddr_in to = {};
        to.sin_family = AF_INET;
        to.sin_port = htons(port);
        to.sin_addr.s_addr = inet_addr(address);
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

    static bool resolves(const char *name)
    {
        addrinfo hints = {}, *found = nullptr;
        hints.ai_family = AF_INET;
        const bool ok = getaddrinfo(name, nullptr, &hints, &found) == 0 && found;
        if (found)
            freeaddrinfo(found);
        return ok;
    }

    bool internetReachable()
    {
        ifreq through = {};
        if (!netif || esp_netif_get_netif_impl_name(netif, through.ifr_name) != ESP_OK)
            return false;
        const bool address = reaches("8.8.8.8", 53, through) || reaches("1.1.1.1", 443, through) ||
                             reaches("9.9.9.9", 443, through);
        const bool names = address && (resolves("google.com") || resolves("cloudflare.com"));
        diag::event("internet test: %s", !address ? "nothing reachable" : !names ? "names do not resolve" : "ok");
        return names;
    }

    static void output(int pin, int level)
    {
        if (pin < 0)
            return;
        pinMode(pin, OUTPUT);
        digitalWrite(pin, level);
    }

    static bool waitForSync(uint32_t timeoutMs)
    {
        const uint32_t start = millis();
        do
        {
            if (dce->sync() == command_result::OK)
                return true;
            delay(300);
        } while (millis() - start < timeoutMs);
        return false;
    }

    // A PWRKEY pulse toggles the module, so only pulse when it does not answer.
    static bool wake()
    {
        dce->set_mode(esp_modem::modem_mode::COMMAND_MODE); // may still be in data mode after a restart
        if (waitForSync(board::MODEM_PWRKEY < 0 ? 15000 : 5000))
            return true;
        if (board::MODEM_ENABLE < 0) // no way to cut power: it may still be multiplexed
        {
            dce->set_mode(esp_modem::modem_mode::AUTODETECT);
            dce->set_mode(esp_modem::modem_mode::COMMAND_MODE);
            if (waitForSync(3000))
                return true;
        }
        if (board::MODEM_PWRKEY < 0)
            return false;
        for (int attempt = 0; attempt < 3; attempt++)
        {
            const int pressed = board::PWRKEY_INVERTED ? LOW : HIGH;
            output(board::MODEM_PWRKEY, pressed);
            delay(1200);
            output(board::MODEM_PWRKEY, !pressed);
            if (waitForSync(8000))
                return true;
        }
        return false;
    }

    // Three wrong PINs lock a SIM: after a failed try none until restart, and never a rejected PIN again.
    static bool unlockSim()
    {
        const String &pin = config::get().simPin;
        Preferences pref;
        pref.begin("sim", false);
        static bool failed = false;
        if (failed || pin.length() == 0 || pref.getString("bad_pin", "") == pin)
        {
            diag::event("SIM is locked and no usable PIN is set");
            return false;
        }
        const command_result result = dce->set_pin(pin.c_str());
        if (result == command_result::OK)
            return true;
        failed = true;
        if (result == command_result::FAIL) // refused by the SIM, not just a timeout
            pref.putString("bad_pin", pin);
        return false;
    }

    static bool bringUp()
    {
        output(board::MODEM_ENABLE, HIGH);
        output(board::MODEM_DTR, LOW);
        output(board::MODEM_PWRKEY, board::PWRKEY_INVERTED ? HIGH : LOW);

        esp_modem_dte_config_t dteConfig = ESP_MODEM_DTE_DEFAULT_CONFIG();
        dteConfig.task_priority = 10;
        dteConfig.dte_buffer_size = 2048;
        dteConfig.uart_config.port_num = UART_NUM_1;
        dteConfig.uart_config.rx_buffer_size = 2048;
        dteConfig.uart_config.baud_rate = board::SIM800 ? 115200 : 460800;
        dteConfig.uart_config.tx_io_num = board::MODEM_TX;
        dteConfig.uart_config.rx_io_num = board::MODEM_RX;
        dteConfig.uart_config.rts_io_num = -1;
        dteConfig.uart_config.cts_io_num = -1;
        dteConfig.uart_config.flow_control = ESP_MODEM_FLOW_CONTROL_NONE;
        dte = esp_modem::create_uart_dte(&dteConfig);

        esp_netif_config_t netifConfig = ESP_NETIF_DEFAULT_PPP();
        netif = esp_netif_new(&netifConfig);
        if (!dte || !netif)
            return false;
        esp_modem_dce_config_t dceConfig = ESP_MODEM_DCE_DEFAULT_CONFIG(config::get().apn.c_str());
        dce = board::SIM800 ? esp_modem::create_SIM800_dce(&dceConfig, dte, netif)
                            : esp_modem::create_SIM7600_dce(&dceConfig, dte, netif);
        if (!dce || !wake())
        {
            diag::event("no answer from the modem");
            return false;
        }

        bool pinOk = true;
        if (dce->read_pin(pinOk) == command_result::OK && !pinOk && !unlockSim())
            return false;

        std::string reply;
        dce->at("AT+CFUN=1", reply, 9000);
        if (!board::SIM800)
            dce->at("AT+CPMVT=0", reply, 4000); // do not power off on low voltage

        std::string network;
        const uint32_t start = millis();
        while (dce->get_operator_name(network) != command_result::OK || network.empty())
        {
            if (millis() - start > 90000)
            {
                diag::event("not registered on a network");
                return false;
            }
            delay(2000);
        }
        int rssi = 99, ber = 99;
        dce->get_signal_quality(rssi, ber);
        diag::event("network %s, signal %d/31", network.c_str(), rssi);

        isRegistered = true;
        ask("AT+CMGF=1"); // texts as text
        ask("AT+CSCS=\"GSM\"");
        if (board::SIM800)
            ask("AT+GSMBUSY=1"); // refuse every call
        commandsWork = true;
        readTexts(); // before data: this must work when data does not

        xEventGroupClearBits(events, GOT_IP);
        if (!multiplexFailed)
        {
            if (!dce->set_mode(esp_modem::modem_mode::CMUX_MODE))
            {
                if (dce->get_mode() != esp_modem::modem_mode::CMUX_MODE)
                {
                    multiplexFailed = true;
                    commandsWork = false;
                    diag::event("no multiplexing on this modem: restarting it without");
                    return false;
                }
                diag::event("modem refused to start data");
                return false;
            }
        }
        else if (!dce->set_mode(esp_modem::modem_mode::DATA_MODE))
        {
            diag::event("modem refused to start data");
            return false;
        }
        else
            commandsWork = false; // the line now carries only data
        if (!(xEventGroupWaitBits(events, GOT_IP, pdTRUE, pdTRUE, pdMS_TO_TICKS(60000)) & GOT_IP))
        {
            diag::event("no IP address from the network (check APN and data plan)");
            return false;
        }
        diag::event("mobile data up%s", multiplexFailed ? ", calls and texts not handled" : "");
        esp_netif_set_default_netif(netif); // the H2 stays reachable on the Wi-Fi subnet
        if (esp_sntp_enabled())
            esp_sntp_restart(); // ask for the time now, not at the next retry
        return true;
    }

    bool connect()
    {
        if (!events)
        {
            events = xEventGroupCreate();
            esp_netif_init();
            esp_event_loop_create_default();
            esp_event_handler_register(IP_EVENT, IP_EVENT_PPP_GOT_IP, onIp, nullptr);
        }
        shutdown();
        if (bringUp())
            return true;
        if (!commandsWork) // nothing left to listen with
            shutdown();
        return false;
    }

    void shutdown()
    {
        if (dce)
        {
            std::string reply;
            dce->set_mode(esp_modem::modem_mode::COMMAND_MODE);
            dce->at("AT+CFUN=0", reply, 9000); // leave the network cleanly
        }
        dce.reset();
        isRegistered = commandsWork = false;
        if (netif)
            esp_netif_destroy(netif);
        netif = nullptr;
        dte.reset();
        if (board::MODEM_ENABLE >= 0)
        {
            output(board::MODEM_ENABLE, LOW);
            delay(2000); // long enough for a hung modem to lose power
        }
    }
}
