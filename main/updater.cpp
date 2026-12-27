#include "updater.hpp"
#include <Arduino.h>
#include <atomic>
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "board.hpp"
#include "config.hpp"
#include "rules.hpp"
#include "settings.hpp"
#include "uplink.hpp"

namespace updater
{
    static constexpr uint32_t FIRST_CHECK_MS = 2 * 60 * 1000;
    static constexpr uint32_t RETRY_MS = 6 * 60 * 60 * 1000;
    static constexpr uint32_t CONFIRM_DEADLINE_MS = 10 * 60 * 1000;

    static bool (*proven)() = nullptr;
    static bool unconfirmed = false;
    static std::atomic<bool> busy{false}, failed{false};
    static const char *volatile outcome = "not checked";
    static volatile uint32_t dueAt = FIRST_CHECK_MS; // set by the update task when it ends
    static bool requested = false;

    // true if a new image was installed
    static bool install()
    {
        const String url = "https://github.com/" + config::get().updateRepo +
                           "/releases/latest/download/weather-station-" + board::ID + ".bin";
        esp_http_client_config_t http = {};
        http.url = url.c_str();
        http.crt_bundle_attach = esp_crt_bundle_attach;
        http.timeout_ms = 30000;
        http.keep_alive_enable = true;
        http.buffer_size = 4096; // GitHub redirects to a very long signed address
        http.buffer_size_tx = 4096;
        esp_https_ota_config_t ota = {};
        ota.http_config = &http;

        esp_https_ota_handle_t handle = nullptr;
        if (esp_https_ota_begin(&ota, &handle) != ESP_OK)
        {
            outcome = "no release found";
            failed = true;
            return false;
        }
        esp_app_desc_t offered = {}, bad = {};
        const esp_app_desc_t *running = esp_app_get_description();
        const esp_partition_t *invalid = esp_ota_get_last_invalid_partition();
        const char *skip = nullptr;
        int ignored[3];
        if (esp_https_ota_get_img_desc(handle, &offered) != ESP_OK)
            skip = "unreadable release";
        else if (strcmp(offered.project_name, running->project_name) != 0)
            skip = "release is for another project";
        else if (!rules::parseVersion(running->version, ignored))
            skip = "development build";
        else if (!rules::newerVersion(offered.version, running->version))
            skip = "up to date";
        else if (invalid && esp_ota_get_partition_description(invalid, &bad) == ESP_OK &&
                 strcmp(bad.version, offered.version) == 0)
            skip = "latest release was rolled back";
        if (skip)
        {
            outcome = skip;
            esp_https_ota_abort(handle);
            return false;
        }

        uplink::pause(true); // only for the download: commands sent meanwhile are lost
        Serial.printf("updating %s -> %s\n", running->version, offered.version);
        esp_err_t result;
        while ((result = esp_https_ota_perform(handle)) == ESP_ERR_HTTPS_OTA_IN_PROGRESS)
            vTaskDelay(1);
        if (result == ESP_OK && esp_https_ota_is_complete_data_received(handle))
        {
            if (esp_https_ota_finish(handle) == ESP_OK)
                return true;
        }
        else
            esp_https_ota_abort(handle);
        outcome = "download failed";
        failed = true;
        return false;
    }

    static void task(void *)
    {
        failed = false;
        if (install())
            esp_restart();
        uplink::pause(false);
        // spread a fleet's daily checks, and come back sooner after a failure
        dueAt = millis() + (failed ? RETRY_MS : settings::UPDATE_CHECK_PERIOD_MS) + esp_random() % (60 * 60 * 1000);
        Serial.printf("update check: %s\n", outcome);
        busy = false;
        vTaskDelete(nullptr);
    }

    void begin(bool netProven(void))
    {
        proven = netProven;
        esp_ota_img_states_t state;
        unconfirmed = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
                      state == ESP_OTA_IMG_PENDING_VERIFY;
    }

    void request() { requested = true; }

    bool idle() { return !busy && !unconfirmed; }

    const char *result() { return outcome; }

    void tick()
    {
        if (unconfirmed)
        {
            if (proven())
            {
                esp_ota_mark_app_valid_cancel_rollback();
                unconfirmed = false;
            }
            else if (millis() > CONFIRM_DEADLINE_MS)
                esp_ota_mark_app_invalid_rollback_and_reboot();
            return; // no further update until this image is accepted
        }
        if (config::trialPending())
            return; // a restart now would roll the firmware back
        const config::Config &c = config::get();
        const bool scheduled = board::RELEASED && c.autoUpdate && (int32_t)(millis() - dueAt) >= 0;
        if (busy || (!requested && !scheduled) || !uplink::connected() || c.updateRepo.length() == 0)
            return;
        if (!board::RELEASED)
        {
            outcome = "no releases for custom wiring";
            requested = false;
            return;
        }
        requested = false;
        busy = true;
        if (xTaskCreate(task, "update", 10240, nullptr, 2, nullptr) != pdPASS)
            busy = false;
    }
}
