#include "calibration.hpp"
#include <Preferences.h>
#include "settings.hpp"

namespace calibration
{
    static logic::Profile profiles[PROFILES];
    static int current = 1;

    static const char *key(int number)
    {
        static const char *const keys[PROFILES] = {"p1", "p2", "p3"};
        return keys[number - 1];
    }

    static logic::Profile defaults()
    {
        logic::Profile p;
        for (const auto &row : settings::DEFAULT_CALIBRATION)
            p.rows[p.count++] = {row.from, row.to, row.percent};
        p.hysteresisPct = settings::DEFAULT_HYSTERESIS_PCT;
        p.debounceS = settings::DEFAULT_DEBOUNCE_S;
        return p;
    }

    void begin()
    {
        Preferences pref;
        pref.begin("cal", false);
        for (int i = 0; i < PROFILES; i++)
        {
            logic::Profile &p = profiles[i];
            const bool stored = pref.getBytesLength(key(i + 1)) == sizeof(p) &&
                                pref.getBytes(key(i + 1), &p, sizeof(p)) == sizeof(p) && logic::valid(p);
            if (!stored)
                p = defaults();
        }
        const int saved = pref.getInt("active", 1);
        current = saved >= 1 && saved <= PROFILES ? saved : 1;
    }

    const logic::Profile &active() { return profiles[current - 1]; }

    int activeNumber() { return current; }

    // {"rows":[[from,to,percent],...],"hysteresis_pct":10,"debounce_s":30}
    const char *set(int number, JsonVariantConst message)
    {
        if (number < 1 || number > PROFILES)
            return "profile must be 1, 2 or 3";
        const JsonArrayConst rows = message["rows"];
        if (rows.isNull() || rows.size() < 1 || rows.size() > logic::MAX_ROWS)
            return "rows: 1 to 16 entries of [from,to,percent]";
        logic::Profile p;
        p.hysteresisPct = message["hysteresis_pct"] | settings::DEFAULT_HYSTERESIS_PCT;
        p.debounceS = message["debounce_s"] | settings::DEFAULT_DEBOUNCE_S;
        for (JsonVariantConst row : rows)
        {
            if (row.size() != 3 || !row[0].is<float>() || !row[1].is<float>() || !row[2].is<int>())
                return "each row is [from,to,percent]";
            p.rows[p.count++] = {row[0].as<float>(), row[1].as<float>(), row[2].as<int>()};
        }
        if (!logic::valid(p))
            return "rows must start at 0 and join without gaps; percent 0-100, hysteresis 0-50, debounce 0-3600";

        Preferences pref;
        pref.begin("cal", false);
        if (pref.putBytes(key(number), &p, sizeof(p)) != sizeof(p))
            return "could not save";
        profiles[number - 1] = p;
        return nullptr;
    }

    bool activate(int number)
    {
        if (number < 1 || number > PROFILES)
            return false;
        Preferences pref;
        pref.begin("cal", false);
        pref.putInt("active", number);
        current = number;
        return true;
    }

    void describe(int number, JsonDocument &out)
    {
        const logic::Profile &p = profiles[number - 1];
        out["profile"] = number;
        out["active"] = number == current;
        out["hysteresis_pct"] = p.hysteresisPct;
        out["debounce_s"] = p.debounceS;
        JsonArray rows = out["rows"].to<JsonArray>();
        for (int i = 0; i < p.count; i++)
        {
            JsonArray row = rows.add<JsonArray>();
            row.add(p.rows[i].from);
            row.add(p.rows[i].to);
            row.add(p.rows[i].percent);
        }
    }
}
