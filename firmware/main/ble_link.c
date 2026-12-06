/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ble_link.h"

#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "sdkconfig.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "chunker.h"

static const char *TAG = "ble_link";

void ble_store_config_init(void); /* NimBLE NVS store; no public header */

/* 0000XXXX-ba2a-46c9-ae49-01b0961f68bb, stored least-significant first. */
#define KTS_UUID128(id16)                                                 \
    BLE_UUID128_INIT(0xbb, 0x68, 0x1f, 0x96, 0xb0, 0x01, 0x49, 0xae,      \
                     0xc9, 0x46, 0x2a, 0xba,                              \
                     (uint8_t)((id16) & 0xff), (uint8_t)((id16) >> 8),    \
                     0x00, 0x00)

static const ble_uuid128_t UUID_SVC = KTS_UUID128(0x0001);
static const ble_uuid128_t UUID_TX = KTS_UUID128(0x0002); /* app -> TNC */
static const ble_uuid128_t UUID_RX = KTS_UUID128(0x0003); /* TNC -> app */

#if CONFIG_QBK_ACARS
/* Nordic UART Service, 6E40XXXX-B5A3-F393-E0A9-E50E24DCCA9E: any BLE
 * terminal app shows the ACARS text lines. Writes from the app are ignored. */
#define NUS_UUID128(id16)                                                 \
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,      \
                     0x93, 0xf3, 0xa3, 0xb5,                              \
                     (uint8_t)((id16) & 0xff), (uint8_t)((id16) >> 8),    \
                     0x40, 0x6e)
static const ble_uuid128_t UUID_NUS_SVC = NUS_UUID128(0x0001);
static const ble_uuid128_t UUID_NUS_RX = NUS_UUID128(0x0002); /* app -> us */
static const ble_uuid128_t UUID_NUS_TX = NUS_UUID128(0x0003); /* us -> app */
#endif

#if CONFIG_QBK_BLE_REQUIRE_ENCRYPTION
#define TX_SEC BLE_GATT_CHR_F_WRITE_ENC
#define RX_SEC BLE_GATT_CHR_F_READ_ENC
#else
#define TX_SEC 0
#define RX_SEC 0
#endif

static struct {
    bridge_t *bridge;
    uint16_t conn;
    uint16_t h_rx;
    uint16_t h_batt;
    uint16_t h_nus_tx;
    volatile bool nus_subscribed;
    ble_link_text_rx_cb text_rx;
    uint8_t own_addr_type;
    uint8_t battery;
} s = { .conn = BLE_HS_CONN_HANDLE_NONE, .battery = 100 };

static void advertise(void);

static bool link_allowed(uint16_t conn)
{
#if CONFIG_QBK_BLE_REQUIRE_ENCRYPTION
    struct ble_gap_conn_desc d;
    return ble_gap_conn_find(conn, &d) == 0 && d.sec_state.encrypted;
#else
    (void)conn;
    return true;
#endif
}

/* ---- GATT --------------------------------------------------------------- */

static int kiss_access(uint16_t conn, uint16_t attr,
                       struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)attr;
    (void)arg;
    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        if (!link_allowed(conn)) {
            return BLE_ATT_ERR_INSUFFICIENT_ENC;
        }
        /* Feed the mbuf chain piece by piece: no size limit, no copy
         * buffer. The bridge reassembles KISS frames across writes. */
        for (struct os_mbuf *om = ctxt->om; om != NULL;
             om = SLIST_NEXT(om, om_next)) {
            bridge_on_ble_write(s.bridge, om->om_data, om->om_len);
        }
        return 0;
    }
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        /* RX is a notify stream; a read has nothing meaningful to return
         * (the spec does not require read support). Answer empty. */
        return 0;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

#if CONFIG_QBK_ACARS
static int nus_access(uint16_t conn, uint16_t attr,
                      struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)attr;
    (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return 0;
    }
    /* Commands change the clock and the stored position: hold them to the
     * same link policy as the KISS characteristics. */
    if (!link_allowed(conn)) {
        return BLE_ATT_ERR_INSUFFICIENT_ENC;
    }
    if (s.text_rx != NULL) {
        for (struct os_mbuf *om = ctxt->om; om != NULL;
             om = SLIST_NEXT(om, om_next)) {
            if (om->om_len > 0) {
                s.text_rx(om->om_data, om->om_len);
            }
        }
    }
    return 0;
}
#endif

#if CONFIG_QBK_BATTERY_ADC
static int batt_access(uint16_t conn, uint16_t attr,
                       struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn;
    (void)attr;
    (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    return os_mbuf_append(ctxt->om, &s.battery, 1) == 0
               ? 0
               : BLE_ATT_ERR_INSUFFICIENT_RES;
}
#endif

static const struct ble_gatt_svc_def gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &UUID_SVC.u,
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {
                    .uuid = &UUID_TX.u,
                    .access_cb = kiss_access,
                    .flags = BLE_GATT_CHR_F_WRITE |
                             BLE_GATT_CHR_F_WRITE_NO_RSP | TX_SEC,
                },
                {
                    .uuid = &UUID_RX.u,
                    .access_cb = kiss_access,
                    .flags = BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ |
                             RX_SEC,
                    .val_handle = &s.h_rx,
                },
                { 0 },
            },
    },
#if CONFIG_QBK_ACARS
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &UUID_NUS_SVC.u,
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {
                    .uuid = &UUID_NUS_RX.u,
                    .access_cb = nus_access,
                    .flags = BLE_GATT_CHR_F_WRITE |
                             BLE_GATT_CHR_F_WRITE_NO_RSP,
                },
                {
                    .uuid = &UUID_NUS_TX.u,
                    .access_cb = nus_access,
                    .flags = BLE_GATT_CHR_F_NOTIFY,
                    .val_handle = &s.h_nus_tx,
                },
                { 0 },
            },
    },
#endif
#if CONFIG_QBK_BATTERY_ADC
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(0x180F),
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {
                    .uuid = BLE_UUID16_DECLARE(0x2A19),
                    .access_cb = batt_access,
                    .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                    .val_handle = &s.h_batt,
                },
                { 0 },
            },
    },
#endif
    { 0 },
};

/* ---- GAP ---------------------------------------------------------------- */

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            advertise();
            break;
        }
        s.conn = event->connect.conn_handle;
        bridge_set_ble_connected(s.bridge, true);
        ESP_LOGI(TAG, "phone connected");
        {
            /* 1200 bd traffic is slow: 30-50 ms keeps latency fine and
             * the radio duty cycle low. iOS has the last word. */
            struct ble_gap_upd_params p = {
                .itvl_min = 24,  /* 30 ms   (1.25 ms units) */
                .itvl_max = 40,  /* 50 ms                    */
                .latency = 0,
                .supervision_timeout = 400, /* 4 s (10 ms units) */
            };
            ble_gap_update_params(s.conn, &p);
        }
        break;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "phone disconnected (reason 0x%x)",
                 event->disconnect.reason);
        s.conn = BLE_HS_CONN_HANDLE_NONE;
        s.nus_subscribed = false;
        if (s.text_rx != NULL) {
            s.text_rx(NULL, 0); /* drop a half-received command line */
        }
        bridge_set_ble_connected(s.bridge, false);
        advertise();
        break;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        break;

    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "ATT MTU %u -> %u bytes per notification",
                 event->mtu.value,
                 (unsigned)chunk_size_for_mtu(event->mtu.value));
        bridge_set_mtu(s.bridge, event->mtu.value);
        break;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s.h_rx) {
            ESP_LOGI(TAG, "RX notifications %s",
                     event->subscribe.cur_notify ? "on" : "off");
            bridge_set_ble_subscribed(s.bridge, event->subscribe.cur_notify);
        } else if (event->subscribe.attr_handle == s.h_nus_tx) {
            ESP_LOGI(TAG, "text (UART) notifications %s",
                     event->subscribe.cur_notify ? "on" : "off");
            s.nus_subscribed = event->subscribe.cur_notify;
        }
        break;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        /* The phone forgot us: drop the old bond and pair again. */
        struct ble_gap_conn_desc d;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &d) == 0) {
            ble_store_util_delete_peer(&d.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    default:
        break;
    }
    return 0;
}

static void advertise(void)
{
    /* ADV: flags + the 128-bit service UUID (apps scan for it).
     * Scan response: the name (no room for both in 31 bytes). */
    struct ble_hs_adv_fields adv = { 0 };
    adv.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    adv.uuids128 = (ble_uuid128_t *)&UUID_SVC;
    adv.num_uuids128 = 1;
    adv.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&adv);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv fields rc=%d", rc);
        return;
    }

    const char *name = ble_svc_gap_device_name();
    struct ble_hs_adv_fields rsp = { 0 };
    rsp.name = (const uint8_t *)name;
    rsp.name_len = (uint8_t)strlen(name);
    rsp.name_is_complete = 1;
    if (rsp.name_len > 29) {
        rsp.name_len = 29;
        rsp.name_is_complete = 0;
    }
    rc = ble_gap_adv_rsp_set_fields(&rsp);
    if (rc != 0) {
        ESP_LOGE(TAG, "scan rsp fields rc=%d", rc);
    }

    struct ble_gap_adv_params p = {
        .conn_mode = BLE_GAP_CONN_MODE_UND,
        .disc_mode = BLE_GAP_DISC_MODE_GEN,
        .itvl_min = 0x00F0, /* 150 ms (0.625 ms units): found quickly,   */
        .itvl_max = 0x0140, /* 200 ms   cheap enough to run forever      */
    };
    rc = ble_gap_adv_start(s.own_addr_type, NULL, BLE_HS_FOREVER, &p,
                           gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "adv start rc=%d", rc);
    }
}

static void on_sync(void)
{
    if (ble_hs_util_ensure_addr(0) != 0 ||
        ble_hs_id_infer_auto(0, &s.own_addr_type) != 0) {
        ESP_LOGE(TAG, "no BLE address");
        return;
    }
    ESP_LOGI(TAG, "advertising as \"%s\"", ble_svc_gap_device_name());
    advertise();
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "host reset, reason %d", reason);
}

static void host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

/* ---- ops ---------------------------------------------------------------- */

int ble_link_op_notify(void *ctx, const uint8_t *data, size_t len)
{
    (void)ctx;
    uint16_t conn = s.conn;
    if (conn == BLE_HS_CONN_HANDLE_NONE) {
        return -1;
    }
    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, (uint16_t)len);
    if (om == NULL) {
        return -1; /* out of mbufs: the bridge keeps the bytes and retries */
    }
    return ble_gatts_notify_custom(conn, s.h_rx, om) == 0 ? 0 : -1;
}

void ble_link_set_text_rx(ble_link_text_rx_cb cb)
{
    s.text_rx = cb;
}

bool ble_link_text_subscribed(void)
{
    return s.nus_subscribed;
}

int ble_link_text_notify(const uint8_t *data, size_t len)
{
    uint16_t conn = s.conn;
    if (conn == BLE_HS_CONN_HANDLE_NONE || !s.nus_subscribed) {
        return -1;
    }
    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, (uint16_t)len);
    if (om == NULL) {
        return -1;
    }
    return ble_gatts_notify_custom(conn, s.h_nus_tx, om) == 0 ? 0 : -1;
}

void ble_link_set_battery(uint8_t percent)
{
#if CONFIG_QBK_BATTERY_ADC
    if (percent != s.battery) {
        s.battery = percent;
        ble_gatts_chr_updated(s.h_batt);
    }
#else
    (void)percent;
#endif
}

esp_err_t ble_link_start(bridge_t *bridge)
{
    s.bridge = bridge;
    ESP_RETURN_ON_ERROR(nimble_port_init(), TAG, "nimble init");

    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO; /* Just Works */
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC |
                                 BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC |
                                   BLE_SM_PAIR_KEY_DIST_ID;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    if (ble_gatts_count_cfg(gatt_svcs) != 0 ||
        ble_gatts_add_svcs(gatt_svcs) != 0) {
        return ESP_FAIL;
    }
    ble_svc_gap_device_name_set(CONFIG_QBK_BLE_NAME);
    ble_store_config_init();

    nimble_port_freertos_init(host_task);
    return ESP_OK;
}
