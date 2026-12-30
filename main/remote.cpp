#include "remote.hpp"
#include <ArduinoJson.h>
#include <Preferences.h>
#include "calibration.hpp"
#include "config.hpp"
#include "diag.hpp"
#include "rules.hpp"
#include "updater.hpp"
#include "uplink.hpp"

namespace remote
{
    static constexpr uint32_t TRIAL_MS = 10 * 60 * 1000;

    static Actions app;
    static uint32_t restartAt = 0;
    static Reply reply = nullptr; // of the command being handled

    // a level set by SMS is remembered through restarts, until "auto"
    static void keepTextLevel(int percent)
    {
        Preferences pref;
        pref.begin("sms", false);
        if (pref.getInt("level", -1) != percent)
            pref.putInt("level", percent);
    }

    static void setManual(int percent, bool bySms)
    {
        keepTextLevel(bySms ? percent : -1);
        app.setManual(percent, bySms);
    }

    void begin(const Actions &actions)
    {
        app = actions;
        Preferences pref;
        pref.begin("sms", false);
        const int level = pref.getInt("level", -1);
        if (level >= 0 && level <= 100)
            app.setManual(level, true);
    }

    // wrong passwords are counted per sender, so a stranger cannot lock the owner out
    struct Sender
    {
        String number;
        int wrong = 0;
        uint32_t blockedAt = 0;
    };

    static Sender &senderOf(const String &number)
    {
        static Sender known[4];
        static int oldest = 0;
        for (Sender &s : known)
            if (s.number == number)
                return s;
        Sender &s = known[oldest = (oldest + 1) % 4];
        s = Sender{number};
        return s;
    }

    void handleText(const String &number, const String &text)
    {
        const String &password = config::get().smsPass;
        if (password.length() == 0)
            return diag::event("text ignored: no SMS password is set");
        Sender &sender = senderOf(number);
        if (sender.blockedAt != 0 && millis() - sender.blockedAt < 60 * 60 * 1000)
            return diag::event("text ignored: too many wrong passwords");
        long level = -1;
        switch (rules::parseText(text.c_str(), password.c_str(), level))
        {
        case rules::Text::Other:
            return diag::event("text ignored: not a command");
        case rules::Text::WrongPassword:
            diag::event("text with a wrong password");
            if (++sender.wrong >= 5)
            {
                sender.blockedAt = millis();
                sender.wrong = 0;
            }
            return;
        case rules::Text::Level:
            diag::event("brightness %ld by SMS", level);
            setManual(level, true);
            break;
        case rules::Text::Auto:
            diag::event("automatic brightness by SMS");
            setManual(-1, false);
            break;
        }
        sender.wrong = 0;
        sender.blockedAt = 0;
        app.sendTelemetry();
    }

    static void publish(const char *leaf, JsonDocument &doc)
    {
        String json;
        serializeJson(doc, json);
        if (reply)
            reply(leaf, json);
        else
            uplink::publish(leaf, json);
    }

    static void respond(const char *command, JsonVariantConst request, const char *error, const char *field = nullptr)
    {
        JsonDocument doc;
        doc["id"] = config::deviceId();
        doc["cmd"] = command;
        if (!request["req"].isNull())
            doc["req"] = request["req"]; // lets the sender match the reply
        doc["ok"] = error == nullptr;
        if (error)
            doc["error"] = error;
        if (field)
            doc["field"] = field;
        publish("response", doc);
        diag::event("cmd %.16s: %s %s", command, error ? error : "ok", field ? field : "");
    }

    // everything a front end needs to build its form; secrets only say whether they are set
    static void sendConfig(JsonVariantConst request)
    {
        const config::Config &c = config::get();
        JsonDocument doc;
        doc["id"] = config::deviceId();
        if (!request["req"].isNull())
            doc["req"] = request["req"];
        doc["factory_passwords"] = !config::passwordsChanged();
        doc["rolled_back"] = config::rolledBack();
        JsonArray fields = doc["fields"].to<JsonArray>();
        static const char *const types[] = {"text", "secret", "number", "flag"};
        for (int i = 0; i < config::FIELD_COUNT; i++)
        {
            const config::Field &f = config::FIELDS[i];
            JsonObject o = fields.add<JsonObject>();
            o["key"] = f.key;
            o["label"] = f.label;
            o["type"] = types[(int)f.type];
            o["min"] = f.min;
            o["max"] = f.max;
            if (!f.remote)
                o["read_only"] = true;
            if (f.type == config::Type::Secret)
                o["set"] = (c.*f.text).length() > 0;
            else if (f.type == config::Type::Text)
                o["value"] = c.*f.text;
            else if (f.type == config::Type::Flag)
                o["value"] = c.*f.number != 0;
            else
                o["value"] = c.*f.number;
        }
        publish("config", doc);
    }

    static void changeConfig(JsonVariantConst request)
    {
        const JsonObjectConst values = request["values"];
        if (values.isNull() || values.size() == 0)
            return respond("cfg_set", request, "values: an object of key and new value");
        if (!updater::idle() || config::trialPending() || restartAt != 0)
            return respond("cfg_set", request, "busy with an update or an earlier change, try again later");

        // a paired phone's link is always encrypted
        const bool encrypted = reply || config::get().mqttUri.startsWith("mqtts://");
        config::Config next = config::get();
        for (const JsonPairConst pair : values)
        {
            const char *key = pair.key().c_str();
            const JsonVariantConst v = pair.value();
            const config::Field *f = config::find(key);
            if (!f)
                return respond("cfg_set", request, "unknown setting", key);
            if (!f->remote)
                return respond("cfg_set", request, "can only be changed on the station's web page", key);
            if (f->type == config::Type::Secret && !encrypted)
                return respond("cfg_set", request, "secrets need an mqtts:// broker", key);
            const bool isText = f->type == config::Type::Text || f->type == config::Type::Secret;
            const bool isFlag = f->type == config::Type::Flag;
            if (isText ? !v.is<const char *>() : !(v.is<long>() || (isFlag && v.is<bool>())))
                return respond("cfg_set", request, "wrong type", key);
            const String value = isText ? String(v.as<const char *>()) : String(v.as<long>());
            if (strcmp(key, "mqtt_uri") == 0 && value.length() == 0)
                return respond("cfg_set", request, "cannot be removed over MQTT", key);
            if (const char *error = config::assign(next, *f, value))
                return respond("cfg_set", request, error, key);
        }
        if (!config::differs(next))
            return respond("cfg_set", request, nullptr); // nothing to do, no restart
        String keys;
        for (const JsonPairConst pair : values)
            keys += String(" ") + pair.key().c_str();
        // someone next to the station can fix a bad value: nothing to try out,
        // and a new station may not reach its broker yet
        diag::event(reply ? "settings changed:%s" : "settings changed, on trial:%s", keys.c_str());
        if (reply)
            config::save(next);
        else
            config::saveOnTrial(next);
        respond("cfg_set", request, nullptr);
        restartAt = millis() + 3000; // let the reply leave first
    }

    static void calibrationCommand(const String &command, JsonVariantConst request)
    {
        const int profile = request["profile"] | 0;
        if (command == "cal_set")
        {
            const char *error = calibration::set(profile, request);
            if (!error && profile == calibration::activeNumber())
                app.calibrationChanged();
            respond("cal_set", request, error);
        }
        else if (command == "cal_activate")
        {
            const bool ok = calibration::activate(profile);
            if (ok)
                app.calibrationChanged();
            respond("cal_activate", request, ok ? nullptr : "profile must be 1, 2 or 3");
        }
        else if (profile < 0 || profile > calibration::PROFILES)
            respond("cal_get", request, "profile must be 1, 2 or 3, or left out for all");
        else
            for (int i = 1; i <= calibration::PROFILES; i++)
                if (profile == 0 || profile == i)
                {
                    JsonDocument doc;
                    calibration::describe(i, doc);
                    doc["id"] = config::deviceId();
                    if (!request["req"].isNull())
                        doc["req"] = request["req"];
                    publish("calibration", doc);
                }
    }

    void handle(const String &message, Reply local)
    {
        reply = local;
        if (message.length() == 0)
            return; // what clearing a retained message looks like
        JsonDocument doc;
        String command = message;
        if (message.startsWith("{"))
        {
            if (deserializeJson(doc, message))
                return respond("?", doc.as<JsonVariantConst>(), "not valid JSON, or longer than 3000 bytes");
            command = doc["cmd"] | "";
        }
        else if (message.startsWith("brightness "))
        {
            command = "brightness";
            long value;
            if (rules::parseNumber(message.c_str() + 11, 0, 100, value))
                doc["value"] = value;
        }
        const JsonVariantConst request = doc.as<JsonVariantConst>();

        if (command == "cal_get" || command == "cal_set" || command == "cal_activate")
            calibrationCommand(command, request);
        else if (command == "cfg_get")
            sendConfig(request);
        else if (command == "cfg_set")
            changeConfig(request);
        else if (command == "log_get")
        {
            JsonDocument reply;
            reply["id"] = config::deviceId();
            if (!request["req"].isNull())
                reply["req"] = request["req"];
            diag::read(reply["lines"].to<JsonArray>());
            publish("log", reply);
        }
        else if (command == "status")
        {
            if (reply)
                reply("telemetry", app.telemetry());
            else
                app.sendTelemetry();
        }
        else if (command == "auto")
        {
            setManual(-1, false);
            respond("auto", request, nullptr);
        }
        else if (command == "brightness")
        {
            const bool ok = request["value"].is<int>() && request["value"].as<int>() >= 0 && request["value"].as<int>() <= 100;
            if (ok)
                setManual(request["value"], false);
            respond("brightness", request, ok ? nullptr : "value: 0 to 100");
        }
        else if (command == "update")
        {
            const bool ready = updater::idle() && !config::trialPending();
            if (ready)
                updater::request();
            respond("update", request, ready ? nullptr : "busy, try again later");
        }
        else if (command == "reboot")
        {
            const bool ready = updater::idle();
            respond("reboot", request, ready ? nullptr : "busy, try again later");
            if (ready)
                restartAt = millis() + 3000;
        }
        else
            respond(command.c_str(), request, "unknown command");
    }

    void tick()
    {
        if (restartAt != 0 && (int32_t)(millis() - restartAt) >= 0)
            ESP.restart();
        if (restartAt != 0 || !config::trialPending())
            return;
        if (uplink::acceptingCommands())
        {
            config::endTrial(true);
            diag::event("new settings kept");
        }
        else if (millis() > TRIAL_MS)
        {
            diag::event("settings rolled back: no broker with them");
            config::endTrial(false);
            ESP.restart();
        }
    }
}
