// Nordic UART service: newline-terminated JSON in both directions. Only a phone
// paired with the 6-digit code (entered once, then bonded) can write or be told.
#include "ble.hpp"
#ifdef CONFIG_STATION_BLE
#include <Preferences.h>
#include <atomic>
#include <string>
#include "config.hpp"
#include "diag.hpp"
#include "esp32-hal-alloc-ble-mem.h" // or Arduino gives the radio's memory away
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "logic.hpp"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

extern "C" void ble_store_config_init(void);

namespace ble
{
    static constexpr size_t MAX_COMMAND = 3000; // as over MQTT
    static constexpr uint32_t PAIR_WITHIN_MS = 60 * 1000;
    static constexpr int ATTEMPTS = 5; // then no pairing for a while
    static constexpr uint32_t LOCK_MS = 5 * 60 * 1000;
    static constexpr uint32_t SETTLE_MS = 60 * 1000; // offline or online this long counts
#ifdef CONFIG_STATION_MODEM_NONE
    static constexpr bool ALWAYS = true; // Wi-Fi only: a phone can always set it up
#else
    static constexpr bool ALWAYS = false;
#endif

    // 6E4000xx-B5A3-F393-E0A9-E50E24DCCA9E, lowest byte first
#define NUS_UUID(n) BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, n, 0x00, 0x40, 0x6e)
    static const ble_uuid128_t SERVICE = NUS_UUID(1), RX = NUS_UUID(2), TX = NUS_UUID(3);

    static QueueHandle_t commands;
    static std::string incoming; // host task only
    static uint16_t txHandle;
    static std::atomic<uint16_t> connection{BLE_HS_CONN_HANDLE_NONE};
    static std::atomic<bool> paired{false};
    static std::atomic<uint32_t> connectedAt{0}, lockedAt{0};
    static int attempts = 0;
    static std::atomic<bool> synced{false}, offered{ALWAYS};
    static uint8_t addressType;
    static char name[20];

    static void advertise();

    static int onWrite(uint16_t, uint16_t, ble_gatt_access_ctxt *context, void *)
    {
        if (context->op != BLE_GATT_ACCESS_OP_WRITE_CHR)
            return BLE_ATT_ERR_UNLIKELY;
        char chunk[512];
        uint16_t length = 0;
        if (ble_hs_mbuf_to_flat(context->om, chunk, sizeof(chunk), &length) != 0)
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        for (uint16_t i = 0; i < length; i++)
        {
            if (chunk[i] != '\n')
            {
                if (incoming.size() <= MAX_COMMAND)
                    incoming += chunk[i];
                continue;
            }
            if (incoming.size() <= MAX_COMMAND)
            {
                String *command = new String(incoming.c_str());
                if (xQueueSend(commands, &command, 0) != pdTRUE)
                    delete command;
            }
            incoming.clear();
        }
        return 0;
    }

    static int onEvent(ble_gap_event *event, void *)
    {
        switch (event->type)
        {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status != 0)
                advertise();
            else
            {
                connection = event->connect.conn_handle;
                connectedAt = millis();
                paired = false;
                incoming.clear();
            }
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            connection = BLE_HS_CONN_HANDLE_NONE;
            paired = false;
            advertise();
            break;
        case BLE_GAP_EVENT_ADV_COMPLETE:
            advertise();
            break;
        case BLE_GAP_EVENT_PASSKEY_ACTION:
            if (event->passkey.params.action == BLE_SM_IOACT_DISP)
            {
                // a fixed code can be guessed bit by bit: count every try
                if (++attempts > ATTEMPTS)
                {
                    lockedAt = millis() | 1;
                    attempts = 0;
                    ble_gap_terminate(event->passkey.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
                    break;
                }
                ble_sm_io io = {};
                io.action = BLE_SM_IOACT_DISP;
                io.passkey = config::get().blePin.toInt();
                ble_sm_inject_io(event->passkey.conn_handle, &io);
            }
            break;
        case BLE_GAP_EVENT_ENC_CHANGE:
        {
            ble_gap_conn_desc desc;
            if (event->enc_change.status == 0 && ble_gap_conn_find(event->enc_change.conn_handle, &desc) == 0 &&
                desc.sec_state.authenticated)
            {
                paired = true;
                attempts = 0;
            }
            else
                ble_gap_terminate(event->enc_change.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            break;
        }
        case BLE_GAP_EVENT_REPEAT_PAIRING: // the phone forgot us: pair again, with the code
        {
            ble_gap_conn_desc desc;
            if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0)
                ble_store_util_delete_peer(&desc.peer_id_addr);
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        }
        }
        return 0;
    }

    static void advertise()
    {
        if (!offered || lockedAt != 0)
            return;
        ble_hs_adv_fields fields = {};
        fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
        fields.uuids128 = &SERVICE;
        fields.num_uuids128 = 1;
        fields.uuids128_is_complete = 1;
        ble_gap_adv_set_fields(&fields);
        ble_hs_adv_fields reply = {};
        reply.name = (const uint8_t *)name;
        reply.name_len = strlen(name);
        reply.name_is_complete = 1;
        ble_gap_adv_rsp_set_fields(&reply);
        ble_gap_adv_params params = {};
        params.conn_mode = BLE_GAP_CONN_MODE_UND;
        params.disc_mode = BLE_GAP_DISC_MODE_GEN;
        params.itvl_min = BLE_GAP_ADV_ITVL_MS(200); // leaves the radio to Wi-Fi
        params.itvl_max = BLE_GAP_ADV_ITVL_MS(300);
        ble_gap_adv_start(addressType, nullptr, BLE_HS_FOREVER, &params, onEvent, nullptr);
    }

    static void onSync()
    {
        ble_hs_util_ensure_addr(0);
        ble_hs_id_infer_auto(0, &addressType);
        // a changed code forgets every phone paired with the old one
        Preferences pref;
        pref.begin("ble", false);
        if (pref.getString("pin") != config::get().blePin)
        {
            ble_store_clear();
            pref.putString("pin", config::get().blePin);
        }
        synced = true;
        advertise();
    }

    static void hostTask(void *)
    {
        nimble_port_run();
        nimble_port_freertos_deinit();
    }

    void begin()
    {
        commands = xQueueCreate(4, sizeof(String *));
        if (nimble_port_init() != ESP_OK)
            return diag::event("Bluetooth did not start");

        ble_hs_cfg.sync_cb = onSync;
        ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
        ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY; // the phone types the code
        ble_hs_cfg.sm_bonding = 1;
        ble_hs_cfg.sm_mitm = 1;
        ble_hs_cfg.sm_sc = 1;
        ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
        ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

        static ble_gatt_chr_def characteristics[3] = {};
        characteristics[0].uuid = &RX.u;
        characteristics[0].access_cb = onWrite;
        characteristics[0].flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN;
        characteristics[1].uuid = &TX.u;
        characteristics[1].access_cb = onWrite; // refuses: notify only
        characteristics[1].flags = BLE_GATT_CHR_F_NOTIFY;
        characteristics[1].val_handle = &txHandle;
        static ble_gatt_svc_def services[2] = {};
        services[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
        services[0].uuid = &SERVICE.u;
        services[0].characteristics = characteristics;

        ble_svc_gap_init();
        ble_svc_gatt_init();
        ble_gatts_count_cfg(services);
        ble_gatts_add_svcs(services);
        const String &id = config::deviceId();
        snprintf(name, sizeof(name), "station-%s", id.c_str() + id.length() - 4);
        ble_svc_gap_device_name_set(name);
        ble_store_config_init();
        nimble_port_freertos_init(hostTask);
        diag::event("Bluetooth setup as %s", name);
    }

    void tick(bool online)
    {
        static logic::Steady link(true); // a starting station gets a minute to connect
        const bool wanted = ALWAYS || !link.update(online, millis(), SETTLE_MS);
        if (wanted != offered)
        {
            offered = wanted;
            diag::event(wanted ? "offline: Bluetooth setup offered" : "online: Bluetooth setup hidden");
        }
        const uint16_t handle = connection;
        if (handle != BLE_HS_CONN_HANDLE_NONE && !paired && millis() - connectedAt > PAIR_WITHIN_MS)
        {
            connectedAt = millis();
            ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM); // do not hold the only place
        }
        if (lockedAt != 0 && millis() - lockedAt > LOCK_MS)
            lockedAt = 0;
        // a phone already connected stays, whatever the internet does
        if (!synced || handle != BLE_HS_CONN_HANDLE_NONE)
            return;
        const bool wantedNow = offered && lockedAt == 0;
        if (wantedNow && !ble_gap_adv_active())
            advertise();
        else if (!wantedNow && ble_gap_adv_active())
            ble_gap_adv_stop();
    }

    const char *state()
    {
        return connection != BLE_HS_CONN_HANDLE_NONE ? "phone connected" : offered ? "offered" : "hidden while online";
    }

    bool nextCommand(String &command)
    {
        String *next = nullptr;
        if (!commands || xQueueReceive(commands, &next, 0) != pdTRUE)
            return false;
        command = *next;
        delete next;
        return paired;
    }

    void send(const char *leaf, const String &json)
    {
        const uint16_t handle = connection;
        if (handle == BLE_HS_CONN_HANDLE_NONE || !paired)
            return;
        const String line = String("{\"leaf\":\"") + leaf + "\",\"data\":" + json + "}\n";
        const size_t most = ble_att_mtu(handle) - 3;
        for (size_t at = 0; at < line.length(); at += most)
        {
            const size_t length = min(most, line.length() - at);
            int result = BLE_HS_ENOMEM;
            for (int tries = 0; tries < 100 && result == BLE_HS_ENOMEM; tries++)
            {
                os_mbuf *buffer = ble_hs_mbuf_from_flat(line.c_str() + at, length);
                if (buffer)
                    result = ble_gatts_notify_custom(handle, txHandle, buffer); // takes the buffer
                if (result == BLE_HS_ENOMEM)
                    delay(10);
            }
            if (result != 0)
                return;
        }
    }
}
#endif
