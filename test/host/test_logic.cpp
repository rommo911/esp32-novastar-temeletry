// Build and run: g++ -std=c++17 -Wall -I../../main -I../../components/platform/rtc -o /tmp/t test_logic.cpp && /tmp/t
#include "blink.hpp"
#include "logic.hpp"
#include "civil_time.hpp"
#include "rules.hpp"
#include "sun_table_aleppo.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include "link_watch.hpp"
#include "path_choice.hpp"

static logic::Profile table()
{
    logic::Profile p;
    p.count = 3;
    p.hysteresisPct = 10;
    p.debounceS = 30;
    p.rows[0] = {0, 100, 10};
    p.rows[1] = {100, 1000, 40};
    p.rows[2] = {1000, 100000, 90};
    return p;
}

int main()
{
    // single LED patterns: each state has its own rhythm
    {
        using blink::level;
        using P = blink::Pattern;
        assert(level(P::Breathe, 0, 96) == 0 && level(P::Breathe, 2000, 96) == 96 && level(P::Breathe, 1000, 96) == 24);
        assert(level(P::Double, 0, 96) == 96 && level(P::Double, 150, 96) == 0 && level(P::Double, 300, 96) == 96);
        assert(level(P::Fast, 50, 96) == 96 && level(P::Fast, 150, 96) == 0);
        assert(level(P::Slow, 400, 96) == 96 && level(P::Slow, 600, 96) == 0);
    }

    assert(logic::smoothingWeight(2, 0) == 1.0f);
    assert(std::fabs(logic::smoothingWeight(2, 9) - 0.2f) < 0.01f); // the factory value
    logic::Fade fade;
    assert(fade.update(-1, 80, 0, 10000) == 80);  // level unknown: at once
    assert(fade.update(20, 80, 0, 0) == 80);      // fading off
    assert(fade.update(20, 80, 1000, 10000) == 20);
    assert(fade.update(20, 80, 6000, 10000) == 50);
    assert(fade.update(50, 80, 11000, 10000) == 80);
    assert(fade.update(80, 80, 5000, 10000) == 80); // still there after the clock wraps
    assert(fade.update(50, 10, 20000, 10000) == 50); // a new aim starts where we are
    assert(fade.update(50, 10, 25000, 10000) == 30);

    logic::Fade slope; // automatic: a percent each second
    assert(slope.update(20, 80, 0, logic::Fade::AUTO) == 20);
    assert(slope.update(20, 80, 30000, logic::Fade::AUTO) == 50);
    assert(slope.update(50, 80, 60000, logic::Fade::AUTO) == 80);
    assert(slope.update(80, 75, 70000, logic::Fade::AUTO) == 80);
    assert(slope.update(80, 75, 72000, logic::Fade::AUTO) == 78);

    logic::Steady online(true);
    assert(online.update(false, 0, 60000));
    assert(online.update(true, 30000, 60000));
    assert(online.update(false, 40000, 60000)); // a blip starts the minute again
    assert(!online.update(false, 100000, 60000));
    assert(!online.update(true, 110000, 60000));
    assert(online.update(true, 170000, 60000));

    // datasheet sample: CH0=5000, CH1=525, ALSIT 400 ms, gain 1
    assert(std::fabs(logic::apdsLux(5000, 525, 400.0f, 1) - 238.8f) < 2.0f);
    assert(logic::apdsLux(100, 5000, 100.0f, 1) == 0.0f); // never negative

    const logic::Profile p = table();
    assert(logic::valid(p));
    assert(logic::bandFor(p, -1) == 0 && logic::bandFor(p, 99) == 0 && logic::bandFor(p, 100) == 1);
    assert(logic::bandFor(p, 5000000) == 2);

    logic::Profile bad = p;
    bad.count = 0;
    assert(!logic::valid(bad));
    bad = p, bad.rows[0].from = 5; // must start at 0
    assert(!logic::valid(bad));
    bad = p, bad.rows[1].from = 150; // gap
    assert(!logic::valid(bad));
    bad = p, bad.rows[2].percent = 101;
    assert(!logic::valid(bad));
    bad = p, bad.hysteresisPct = 80;
    assert(!logic::valid(bad));

    logic::Bands bands;
    assert(bands.update(p, 50, 0) == 0);          // first reading applies at once
    assert(bands.update(p, 105, 1000) == 0);      // inside hysteresis (110)
    assert(bands.update(p, 200, 2000) == 0);      // debounce starts
    assert(bands.update(p, 200, 31000) == 0);     // 29 s
    assert(bands.update(p, 200, 32000) == 1);     // 30 s
    assert(bands.update(p, 95, 33000) == 1);      // inside hysteresis (90)
    assert(bands.update(p, 50, 34000) == 1);
    assert(bands.update(p, 200, 40000) == 1);     // back: timer cancelled
    assert(bands.update(p, 50, 50000) == 1);
    assert(bands.update(p, 50, 79000) == 1);
    assert(bands.update(p, 50, 80000) == 0);
    assert(bands.update(p, 500, 81000) == 0);     // still rising while the target band changes
    assert(bands.update(p, 5000, 111000) == 2);
    bands.reset();
    assert(bands.update(p, 500, 0) == 1);

    // epoch <-> UTC fields
    assert(civil::toEpoch(1970, 1, 1, 0, 0, 0) == 0);
    assert(civil::toEpoch(2026, 6, 21, 12, 0, 0) == 1782043200);
    assert(civil::bcd(59) == 0x59 && civil::fromBcd(0x59) == 59);

    // Aleppo 2027, table in UTC (Syria is UTC+3)
    assert(logic::isDay(SUN_ALEPPO, civil::toEpoch(2027, 6, 21, 9, 0, 0)));
    assert(!logic::isDay(SUN_ALEPPO, civil::toEpoch(2027, 6, 21, 1, 30, 0)));  // 04:30 local
    assert(logic::isDay(SUN_ALEPPO, civil::toEpoch(2027, 6, 21, 2, 45, 0)));   // 05:45 local
    assert(logic::isDay(SUN_ALEPPO, civil::toEpoch(2027, 6, 21, 16, 30, 0)));  // 19:30 local
    assert(!logic::isDay(SUN_ALEPPO, civil::toEpoch(2027, 6, 21, 17, 15, 0))); // 20:15 local
    assert(!logic::isDay(SUN_ALEPPO, civil::toEpoch(2027, 12, 21, 4, 15, 0))); // 07:15 local
    assert(logic::isDay(SUN_ALEPPO, civil::toEpoch(2027, 12, 21, 5, 0, 0)));   // 08:00 local
    assert(!logic::isDay(SUN_ALEPPO, civil::toEpoch(2027, 12, 21, 14, 45, 0))); // 17:45 local
    assert(logic::isDay(SUN_ALEPPO, civil::toEpoch(2028, 12, 31, 9, 0, 0)));   // leap day 366

    // DHT frames: humidity, temperature, checksum
    float t = 0, h = 0;
    const uint8_t dht22[5] = {0x02, 0x8C, 0x01, 0x5F, 0xEE};
    assert(logic::dhtDecode(dht22, true, t, h));
    assert(std::fabs(h - 65.2f) < 0.01f && std::fabs(t - 35.1f) < 0.01f);
    const uint8_t frost[5] = {0x02, 0x8C, 0x80, 0x65, 0x73};
    assert(logic::dhtDecode(frost, true, t, h) && std::fabs(t + 10.1f) < 0.01f);
    const uint8_t dht11[5] = {45, 0, 23, 4, 72};
    assert(logic::dhtDecode(dht11, false, t, h) && h == 45 && std::fabs(t - 23.4f) < 0.01f);
    const uint8_t corrupt[5] = {0x02, 0x8C, 0x01, 0x5F, 0x00};
    assert(!logic::dhtDecode(corrupt, true, t, h));
    // SHT3x frames: temperature, checksum, humidity, checksum
    const uint8_t example[2] = {0xBE, 0xEF};
    assert(logic::shtCrc(example) == 0x92); // the data sheet's example
    uint8_t sht[6] = {0x66, 0x66, 0, 0x80, 0x00, 0};
    sht[2] = logic::shtCrc(sht);
    sht[5] = logic::shtCrc(sht + 3);
    assert(logic::shtDecode(sht, t, h) && std::fabs(t - 25.0f) < 0.01f && std::fabs(h - 50.0f) < 0.01f);
    sht[4] ^= 1;
    assert(!logic::shtDecode(sht, t, h));
    // releases
    assert(rules::newerVersion("v1.10.0", "v1.9.0"));
    assert(!rules::newerVersion("v1.9.0", "v1.10.0"));
    assert(!rules::newerVersion("v1.2.0", "v1.2.0"));
    assert(!rules::newerVersion("v1.2.0", "v1.2.0-3-gabc123-dirty"));
    assert(!rules::newerVersion("v2.0.0", "v1.2.0-3-gabc123"));
    assert(!rules::newerVersion("v2.0.0", "v1.2.0-dirty"));
    assert(!rules::newerVersion("v2.0.0", "abc1234")); // a developer build is left alone
    assert(!rules::newerVersion("latest", "v1.0.0"));
    // web form
    long n;
    assert(rules::parseNumber("8000", 1, 65535, n) && n == 8000);
    assert(!rules::parseNumber("", 1, 9, n) && !rules::parseNumber("5x", 1, 9, n) && !rules::parseNumber("10", 1, 9, n));
    assert(rules::validText("", 0, 5) && rules::validText("", 8, 63) && !rules::validText("", 1, 5));
    assert(!rules::validText("short", 8, 63) && !rules::validText("a\nb", 0, 9) && !rules::validText("toolong", 0, 5));
    assert(rules::validRepo("") && rules::validRepo("rommo911/esp32-novastar-temeletry") && rules::validRepo("a-b/c_d.e"));
    assert(!rules::validRepo("-a/b") && !rules::validRepo("a_b/c") && !rules::validRepo("a/..") && !rules::validRepo("a/"));
    assert(!rules::validRepo("noslash") && !rules::validRepo("a/b/c") && !rules::validRepo("a/b?x") && !rules::validRepo("/b"));
    assert(rules::validBroker("") && rules::validBroker("mqtts://h:8883") && !rules::validBroker("http://h"));
    assert(rules::validTopic("test/stations") && !rules::validTopic("") && !rules::validTopic("a/#"));
    assert(!rules::validTopic("/a") && !rules::validTopic("a/") && !rules::validTopic("a b") && !rules::validTopic("a/+/b"));
    for (const char *good : {"192.168.1.50", "h2.local", "broker.example.com", "a", "10.0.0.255", "x-1.example"})
        assert(rules::validHost(good));
    for (const char *bad : {"", "192.168.1", "192.168.1.256", "1.2.3.4.5", "-a.com", "a-.com", "a..b", ".a", "a.", "http://a", "a b", "a:80"})
        assert(!rules::validHost(bad));
    assert(rules::validBroker("mqtts://broker.example.com:8899") && rules::validBroker("mqtt://10.0.0.2"));
    for (const char *bad : {"mqtts://", "mqtts://:8883", "mqtts://h:", "mqtts://h:0", "mqtts://h:65536", "mqtts://h:88x",
                            "mqtts://h: 88", "mqtts://h/path", "h:8883", "mqtts://u@h"})
        assert(!rules::validBroker(bad));
    assert(rules::validApn("") && rules::validApn("internet.mtn-sy") && !rules::validApn("a b") && !rules::validApn("a\"b"));
    assert(rules::validPin("") && rules::validPin("1234") && !rules::validPin("123") && !rules::validPin("12a4") && !rules::validPin("123456789"));
    long level = -1;
    assert(rules::parseText("s3cret7 40", "s3cret7", level) == rules::Text::Level && level == 40);
    assert(rules::parseText("  s3cret7   AuTo \r", "s3cret7", level) == rules::Text::Auto);
    assert(rules::parseText("guess99 40", "s3cret7", level) == rules::Text::WrongPassword);
    assert(rules::parseText("S3cret7 40", "s3cret7", level) == rules::Text::WrongPassword);
    assert(rules::parseText("anything 40", "", level) == rules::Text::WrongPassword);
    for (const char *other : {"", "s3cret7", "s3cret7 101", "s3cret7 40 now", "Your balance is low", "s3cret7 on"})
        assert(rules::parseText(other, "s3cret7", level) == rules::Text::Other);
    const auto texts = rules::parseTextList("\r\n+CMGL: 3,\"REC UNREAD\",\"+100\",,\"d\"\r\ns3cret7 40\r\n+CMGL: 7,\"REC READ\",\"+100\"\r\n\r\n\r\nOK\r\n");
    assert(texts.size() == 2 && texts[0].index == 3 && texts[0].sender == "+100" && texts[0].body == "s3cret7 40" && texts[1].index == 7 && texts[1].body == "");
    assert(rules::parseTextList("\r\nOK\r\n").empty());
    assert(rules::incomingCall("\r\n+CLCC: 1,1,4,0,0,\"+100\",145\r\n\r\nOK\r\n"));
    assert(!rules::incomingCall("\r\n+CLCC: 1,0,0,1,0\r\nOK\r\n") && !rules::incomingCall("\r\nOK\r\n"));
    {
        const uint32_t min = 60000;
        LinkWatch w;
        assert(!w.testDue(1000) && !w.testDue(1000 + 2 * min - 1) && w.testDue(1000 + 2 * min));
        // internet fine: a broker outage, however long, restarts nothing
        uint32_t now = 1000 + 2 * min;
        for (int i = 0; i < 100; i++, now += 2 * min)
        {
            assert(w.testDue(now) && !w.result(now, true));
            assert(!w.testDue(now + min));
        }
        // internet dead: confirmed once, then restart
        assert(w.testDue(now) && !w.result(now, false));
        assert(!w.testDue(now + 29999) && w.testDue(now + 30000) && w.result(now + 30000, false));
        // still dead after the restart: the next one waits at least 5 minutes
        uint32_t restarted = now + 30000;
        for (now = restarted;; now += 1000)
            if (w.testDue(now) && w.result(now, false))
                break;
        assert(now - restarted >= 5 * min && now - restarted < 8 * min);
        for (int i = 0; i < 6; i++) // the gap stops growing at 30 minutes
        {
            restarted = now;
            for (now += 1000;; now += 1000)
                if (w.testDue(now) && w.result(now, false))
                    break;
        }
        assert(now - restarted >= 30 * min && now - restarted < 33 * min);
        w.brokerUp();
        assert(!w.testDue(now) && w.testDue(now + 2 * min) && !w.result(now + 2 * min, false));
    }
    {
        std::string host;
        long port = 0;
        assert(rules::brokerEndpoint("mqtts://broker.example.com:8899", host, port) && host == "broker.example.com" && port == 8899);
        assert(rules::brokerEndpoint("mqtts://a.b", host, port) && port == 8883 && rules::brokerEndpoint("mqtt://a.b", host, port) && port == 1883);
        assert(!rules::brokerEndpoint("", host, port) && !rules::brokerEndpoint("http://a.b", host, port));

        using Path = PathChoice::Path;
        const uint32_t min = 60000;
        PathChoice none; // no Wi-Fi configured: mobile at once
        none.start(0, false, true);
        assert(none.update(1, false, false) == Path::Mobile);
        PathChoice absent;
        absent.start(0, true, true);
        assert(absent.update(19999, false, false) == Path::Deciding && absent.update(20000, false, false) == Path::Mobile);
        PathChoice dead; // joined, but two failed tests
        dead.start(0, true, true);
        assert(dead.testDue(3000, true, true));
        dead.result(3000, false);
        assert(!dead.testDue(3001, true, true) && dead.testDue(8000, true, true));
        dead.result(8000, false);
        assert(dead.path() == Path::Mobile);

        PathChoice p;
        p.start(0, true, true);
        p.result(3000, true);
        assert(p.update(4000, true, true) == Path::Wifi && !p.testDue(100 * min, true, true));
        // Wi-Fi loses the internet: tested after 2 minutes of silence, twice
        uint32_t now = 100 * min;
        p.update(now, true, false);
        assert(!p.testDue(now + 2 * min - 1, true, true) && p.testDue(now + 2 * min, true, true));
        p.result(now += 2 * min, false);
        assert(p.path() == Path::Wifi && p.testDue(now + 30000, true, true));
        p.result(now += 30000, false);
        assert(p.path() == Path::Mobile);
        // back only after three passes in a row
        assert(!p.testDue(now + 2 * min - 1, true, true) && p.testDue(now + 2 * min, true, true));
        p.result(now += 2 * min, true);
        p.result(now += 30000, false);
        p.result(now += 2 * min, true);
        p.result(now += 30000, true);
        assert(p.path() == Path::Mobile);
        p.result(now += 30000, true);
        assert(p.path() == Path::Wifi);
        // internet works but the broker does not answer over Wi-Fi: try mobile, then hold off
        p.update(now, true, false);
        for (int i = 0; i < 2; i++)
            p.result(now + 2 * min, true);
        assert(p.path() == Path::Wifi && p.update(now + 5 * min - 1, true, false) == Path::Wifi);
        now += 5 * min;
        assert(p.update(now, true, false) == Path::Mobile);
        assert(!p.testDue(now + 30 * min - 1, true, true) && p.testDue(now + 30 * min, true, true));
        // with no mobile data to stay on, Wi-Fi is tried again after the usual 2 minutes
        assert(!p.testDue(now + 2 * min - 1, true, false) && p.testDue(now + 2 * min, true, false));
        // Wi-Fi dropping out moves to mobile after 30 s; a blip does not
        PathChoice q;
        q.start(0, true, false);
        q.result(3000, true);
        assert(q.update(10000, false, false) == Path::Wifi && q.update(20000, true, false) == Path::Wifi);
        assert(q.update(30000, false, false) == Path::Wifi && q.update(60000, false, false) == Path::Mobile);
    }
    // readings are reported when they moved enough to matter
    assert(!logic::lightChanged(9, 5) && logic::lightChanged(10, 5) && logic::lightChanged(0, 6));
    assert(!logic::lightChanged(1100, 1000) && logic::lightChanged(1200, 1000) && logic::lightChanged(800, 1000));
    assert(!logic::temperatureChanged(21.9f, 21.0f) && logic::temperatureChanged(22.0f, 21.0f) && logic::temperatureChanged(-1.0f, 0.0f));
    std::puts("ok");
}
