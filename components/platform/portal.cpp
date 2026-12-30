#include "portal.hpp"
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>
#include <sys/time.h>
#include "esp_random.h"
#include "config.hpp"
#include "rtc_chip.hpp"
#include "net.hpp"

namespace portal
{
    static WebServer server(80);
    static DNSServer dns;
    static bool captive = false;
    static String token; // stops other web pages from posting with the browser's login

    static String escape(const String &in)
    {
        String out;
        out.reserve(in.length());
        for (const char c : in)
        {
            if (c == '&')
                out += "&amp;";
            else if (c == '<')
                out += "&lt;";
            else if (c == '>')
                out += "&gt;";
            else if (c == '"')
                out += "&quot;";
            else if (c == '\'')
                out += "&#39;";
            else
                out += c;
        }
        return out;
    }

    static bool allowed()
    {
        const config::Config &c = config::get();
        if (server.authenticate(c.webUser.c_str(), c.webPass.c_str()))
            return true;
        server.requestAuthentication();
        return false;
    }

    static void reply(int code, const String &body)
    {
        server.send(code, "text/html; charset=utf-8",
                    "<!DOCTYPE html><html><head><meta name=viewport content='width=device-width,initial-scale=1'>"
                    "<title>Station</title><style>body{font-family:sans-serif;max-width:32em;margin:auto;padding:1em}"
                    "label{display:block;margin-top:.8em;font-weight:bold}input:not([type=checkbox]),button{width:100%;"
                    "box-sizing:border-box;padding:.6em}pre{background:#eee;padding:.6em;white-space:pre-wrap}</style>"
                    "</head><body>" + body + "</body></html>");
    }

    static void page()
    {
        if (!allowed())
            return;
        const config::Config &c = config::get();
        String body = "<h1>Station " + config::deviceId() + "</h1><pre>" + escape(net::status()) + "</pre>";
        if (!config::passwordsChanged())
            body += "<p><b>Set a new web page password and hotspot password to save.</b></p>";
        body += "<form method=post action=/save autocomplete=off><input type=hidden name=token value=" + token + ">";
        for (int i = 0; i < config::FIELD_COUNT; i++)
        {
            const config::Field &f = config::FIELDS[i];
            const String key = f.key;
            body += "<label>" + String(f.label) + "</label>";
            if (f.type == config::Type::Flag)
                body += "<input type=checkbox name=" + key + " value=1" + (c.*f.number ? " checked" : "") + ">";
            else if (f.type == config::Type::Number)
                body += "<input type=number name=" + key + " value=" + String(c.*f.number) + ">";
            else if (f.type == config::Type::Text)
                body += "<input name=" + key + " value=\"" + escape(c.*f.text) + "\">";
            else
            {
                const bool set = (c.*f.text).length() > 0;
                body += "<input type=password name=" + key + " placeholder='" + (set ? "set; leave empty to keep" : "not set") + "'>";
                if (set && key != "web_pass" && key != "ap_pass")
                    body += "<small><input type=checkbox name=clear_" + key + " value=1> remove</small>";
            }
        }
        body += "<p><button>Save and restart</button></p></form>"
                "<form method=post action=/time onsubmit='this.epoch.value=Math.floor(Date.now()/1000)'>"
                "<input type=hidden name=token value=" + token + "><input type=hidden name=epoch>"
                "<button>Set the clock from this phone or computer</button></form>";
        reply(200, body);
    }

    static bool genuine()
    {
        if (!allowed())
            return false;
        if (server.arg("token") == token)
            return true;
        reply(403, "<p>This form is out of date. <a href=/>Reload</a></p>");
        return false;
    }

    static void save()
    {
        if (!genuine())
            return;
        config::Config next = config::get();
        String problem;
        for (int i = 0; i < config::FIELD_COUNT && problem.length() == 0; i++)
        {
            const config::Field &f = config::FIELDS[i];
            const String key = f.key;
            String value = server.arg(key);
            if (f.type == config::Type::Flag)
                value = server.hasArg(key) ? "1" : "0";
            else if (!server.hasArg(key))
                continue;
            else if (f.type == config::Type::Secret)
            {
                if (server.hasArg("clear_" + key))
                    value = "";
                else if (value.length() == 0)
                    continue;
            }
            if (config::assign(next, f, value))
                problem = f.label;
        }
        const bool factory = next.webPass == "admin-setup" || next.apPass == "station-setup";
        if (problem.length() == 0 && factory)
            problem = "new web page and hotspot passwords";
        if (problem.length() > 0)
        {
            reply(400, "<p>Nothing saved. Check: " + escape(problem) + "</p><p><a href=/>Back</a></p>");
            return;
        }

        if (config::trialPending())
            config::endTrial(true); // someone at the station has the last word
        config::save(next);
        reply(200, "<p>Saved. Restarting.</p>");
        delay(1000);
        ESP.restart();
    }

    static void setClock()
    {
        if (!genuine())
            return;
        const time_t epoch = strtoll(server.arg("epoch").c_str(), nullptr, 10);
        if (epoch < 1767225600) // 2026-01-01
        {
            reply(400, "<p>That time is not plausible.</p>");
            return;
        }
        const timeval tv = {epoch, 0};
        settimeofday(&tv, nullptr);
        rtc_chip::write(epoch);
        reply(200, "<p>Clock set. <a href=/>Back</a></p>");
    }

    void begin()
    {
        char text[17];
        snprintf(text, sizeof(text), "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
        token = text;
        server.on("/", HTTP_GET, page);
        server.on("/save", HTTP_POST, save);
        server.on("/time", HTTP_POST, setClock);
        server.onNotFound([]()
                          {
            // phones probe a known address; redirecting it opens the page by itself
            if (!captive)
            {
                server.send(404, "text/plain", "not found");
                return;
            }
            server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/");
            server.send(302, "text/plain", ""); });
        server.begin();
    }

    void hotspotStarted() { captive = dns.start(53, "*", WiFi.softAPIP()); }

    void hotspotStopped()
    {
        dns.stop();
        captive = false;
    }

    void handle()
    {
        if (captive)
            dns.processNextRequest();
        server.handleClient();
    }
}
