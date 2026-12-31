// Compile-time tuning. No passwords or addresses belong here: those are entered
// on the device's web page and kept in NVS (see config.cpp).
#pragma once
#include <stdint.h>

namespace settings
{
    // Wi-Fi
    static constexpr uint32_t AP_FALLBACK_AFTER_MS = 60 * 1000;
    // With a phone on the hotspot, Wi-Fi retries slow from every 30 s to this
    static constexpr uint32_t RETRY_WITH_CLIENT_MS = 10 * 60 * 1000;

    static constexpr uint32_t UPDATE_CHECK_PERIOD_MS = 24 * 60 * 60 * 1000;

    // Time
    static constexpr const char *TIMEZONE = "<+03>-3";
    static constexpr const char *NTP_SERVER = "pool.ntp.org";
    static constexpr const char *NTP_SERVER_2 = "time.google.com";
    static constexpr const char *NTP_SERVER_3 = "time.cloudflare.com";

    // Lux to screen brightness: {from lux, to lux, percent}. Used for all three
    // profiles until others are sent over MQTT. Rows start at 0 and have no gaps.
    struct CalibrationRow
    {
        float from, to;
        int percent;
    };
    static constexpr CalibrationRow DEFAULT_CALIBRATION[] = {
        {0, 10, 10}, {10, 100, 20}, {100, 1000, 35}, {1000, 3000, 55}, {3000, 5000, 75}, {5000, 200000, 100}};
    static constexpr int DEFAULT_HYSTERESIS_PCT = 10;
    static constexpr int DEFAULT_DEBOUNCE_S = 30;

    static constexpr uint32_t SENSOR_PERIOD_MS = 2000;
    static constexpr uint32_t LIGHT_REPORT_MS = 10 * 1000; // least time between reports of moving light
    static constexpr uint32_t RESEND_MS = 5 * 60 * 1000; // restores the value after an H2 reboot

    // Temperature and humidity
    static constexpr uint32_t I2C_HZ = 10000; // slow on purpose: long or poor wires
    static constexpr uint32_t CLIMATE_PERIOD_MS = 10 * 1000;

    // Indicators
    static constexpr uint8_t LED_LEVEL = 20; // 0..255
    static constexpr uint8_t PLAIN_LED_LEVEL = 96; // peak duty of a single-colour LED
    static constexpr uint32_t BUZZER_HZ = 2700;
}
