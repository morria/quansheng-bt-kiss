/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The recovery sequence (classify the stopped endpoint, restart a halted
 * bulk IN endpoint for ERROR / TIMED_OUT / OVERFLOW, reopen for STALL or a
 * failed restart, re-assert DTR) follows F4HWN's K1Viewer for the M5Stack
 * Tab5 (tools/m5stack/tab5-k1viewer/main/main.c, GPL-3.0-or-later).
 */
#include "usb_link.h"

#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "usb/cdc_acm_host.h"
#include "usb/usb_host.h"

#include "acars_hub.h"
#include "cdc_rx_recovery.h"
#include "kiss.h"

static const char *TAG = "usb_link";

#define RADIO_VID            0x36B7 /* F4HWN native USB (PY32F071, CherryUSB) */
#define RADIO_PID            0xFFFF
#define OPEN_WAIT_MS         1000   /* wait for the radio per attempt        */
#define OPEN_ANY_WAIT_MS     300
#define TX_TIMEOUT_MS        1000
#define HEALTH_CHECK_MS      1000   /* look for a silently stopped endpoint  */
#define REOPEN_MIN_MS        250
#define REOPEN_MAX_MS        4000
#define REOPEN_STABLE_MS     5000   /* a link that lasted this long resets the backoff */
#define CALLBACK_SETTLE_MS   10

typedef enum { EVT_ERROR, EVT_DISCONNECTED } evt_type_t;

typedef struct {
    evt_type_t type;
    int error; /* usb_transfer_status_t for EVT_ERROR */
} link_evt_t;

static struct {
    bridge_t *bridge;
    QueueHandle_t evq;
    SemaphoreHandle_t hdl_mux;  /* guards hdl against tx-during-close       */
    cdc_acm_dev_hdl_t hdl;
    bool notif_disabled;        /* notification endpoint given up on        */
    usb_link_stats_t stats;
} s;

/* ---- callbacks (USB / CDC driver tasks: bounded work only) -------------- */

static bool on_data(const uint8_t *data, size_t len, void *arg)
{
    bridge_on_usb_rx(arg, data, len);
#if CONFIG_QBK_ACARS
    acars_hub_feed(data, len); /* finds ACARS blocks; ignores KISS bytes */
#endif
    return true;
}

static void on_event(const cdc_acm_host_dev_event_data_t *event, void *arg)
{
    (void)arg;
    link_evt_t evt;
    switch (event->type) {
    case CDC_ACM_HOST_DEVICE_DISCONNECTED:
        evt = (link_evt_t){ .type = EVT_DISCONNECTED };
        break;
    case CDC_ACM_HOST_ERROR:
        evt = (link_evt_t){ .type = EVT_ERROR, .error = event->data.error };
        break;
    default:
        return; /* serial state, network connection: unused */
    }
    xQueueSend(s.evq, &evt, 0);
}

static void usb_host_task(void *arg)
{
    (void)arg;
    while (true) {
        uint32_t flags;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
            usb_host_device_free_all();
        }
    }
}

/* ---- open / close ------------------------------------------------------- */

static esp_err_t open_radio(cdc_acm_dev_hdl_t *hdl)
{
    cdc_acm_host_device_config_t cfg = {
        .connection_timeout_ms = OPEN_WAIT_MS,
        .out_buffer_size = BRIDGE_FRAME_WIRE_MAX + 3, /* one whole frame   */
        .in_buffer_size = 512,                        /* multiple of 64    */
        .event_cb = on_event,
        .data_cb = on_data,
        .user_arg = s.bridge,
    };
    esp_err_t err = cdc_acm_host_open(RADIO_VID, RADIO_PID, 0, &cfg, hdl);
#if CONFIG_QBK_USB_ANY_CDC
    if (err == ESP_ERR_NOT_FOUND || err == ESP_ERR_TIMEOUT) {
        cfg.connection_timeout_ms = OPEN_ANY_WAIT_MS;
        err = cdc_acm_host_open(CDC_HOST_ANY_VID, CDC_HOST_ANY_PID, 0, &cfg,
                                hdl);
    }
#endif
    return err;
}

static esp_err_t assert_dtr(cdc_acm_dev_hdl_t hdl)
{
    /* The radio sends only while DTR is asserted (CherryUSB
     * cdc_acm_data_send_with_dtr). RTS is unused. */
    esp_err_t err = cdc_acm_host_set_control_line_state(hdl, true, false);
    return err == ESP_ERR_NOT_SUPPORTED ? ESP_OK : err;
}

static void set_handle(cdc_acm_dev_hdl_t hdl)
{
    xSemaphoreTake(s.hdl_mux, portMAX_DELAY);
    s.hdl = hdl;
    xSemaphoreGive(s.hdl_mux);
}

/* ---- recovery ----------------------------------------------------------- */

typedef enum { REC_DONE, REC_REOPEN } rec_t;

static bool recoverable(int error)
{
    return error == USB_TRANSFER_STATUS_ERROR ||
           error == USB_TRANSFER_STATUS_TIMED_OUT ||
           error == USB_TRANSFER_STATUS_OVERFLOW;
}

static bool disconnect_pending(void)
{
    link_evt_t evt;
    return xQueuePeek(s.evq, &evt, 0) == pdTRUE &&
           evt.type == EVT_DISCONNECTED;
}

/* Runs once the IN pipe is flushed and before it is resubmitted: the data
 * callback cannot run meanwhile, so the radio-side framing can restart. */
static void before_resubmit(void)
{
    /* Nothing to reset: radio -> phone is a byte pipe and the phone's KISS
     * decoder resynchronises on the next FEND. */
}

static rec_t recover_data(cdc_acm_dev_hdl_t hdl, int error)
{
    bool halted = false;
    esp_err_t err = cdc_rx_endpoint_halted(hdl, CDC_RX_ENDPOINT_DATA, &halted);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "cannot check data endpoint: %s", esp_err_to_name(err));
        return REC_REOPEN;
    }
    if (!halted) {
        return REC_DONE; /* a frame was only inside its callback */
    }
    if (!recoverable(error)) {
        ESP_LOGE(TAG, "data endpoint error %d needs a reopen", error);
        return REC_REOPEN;
    }

    err = cdc_rx_recover_bulk_in(hdl, before_resubmit);
    if (err == ESP_OK) {
        err = assert_dtr(hdl); /* the radio dropped DTR on its send timeout */
    }
    if (err == ESP_OK) {
        /* Prove the OUT direction too. A lone FEND is an empty KISS frame:
         * the radio ignores it. */
        const uint8_t fend = KISS_FEND;
        err = cdc_acm_host_data_tx_blocking(hdl, &fend, 1, TX_TIMEOUT_MS);
    }
    if (err == ESP_OK) {
        s.stats.recoveries++;
        ESP_LOGW(TAG, "data endpoint error %d: recovered (#%lu), DTR restored",
                 error, (unsigned long)s.stats.recoveries);
        return REC_DONE;
    }
    s.stats.recovery_failures++;
    ESP_LOGE(TAG, "data endpoint recovery failed: %s", esp_err_to_name(err));
    return REC_REOPEN;
}

static void recover_notification(cdc_acm_dev_hdl_t hdl, int error)
{
    bool halted = false;
    esp_err_t err =
        cdc_rx_endpoint_halted(hdl, CDC_RX_ENDPOINT_NOTIFICATION, &halted);
    if (err == ESP_OK && !halted) {
        return;
    }
    if (err == ESP_OK) {
        err = recoverable(error) ? cdc_rx_recover_notification(hdl)
                                 : ESP_ERR_NOT_SUPPORTED;
    }
    if (err != ESP_OK) {
        /* Serial-state notifications are not used: stop caring. */
        s.notif_disabled = true;
        ESP_LOGW(TAG, "notification endpoint left stopped (%s)",
                 esp_err_to_name(err));
    }
}

/* `error` < 0: periodic health check, no error was reported. */
static rec_t recover_link(cdc_acm_dev_hdl_t hdl, int error)
{
    cdc_rx_endpoint_mask_t stopped = CDC_RX_ENDPOINT_NONE;
    if (cdc_rx_stopped_endpoints(hdl, &stopped) != ESP_OK) {
        return REC_REOPEN;
    }
    if (s.notif_disabled) {
        stopped &= ~CDC_RX_ENDPOINT_NOTIFICATION;
    }
    if (stopped == CDC_RX_ENDPOINT_NONE) {
        if (error < 0) {
            return REC_DONE;
        }
        /* An error with every IN endpoint still polling was an OUT or
         * control transfer: the caller of that transfer saw it fail. */
        ESP_LOGW(TAG, "error %d with no stopped IN endpoint", error);
        return REC_DONE;
    }
    int cause = error < 0 ? USB_TRANSFER_STATUS_ERROR : error;
    rec_t out = REC_DONE;
    if (stopped & CDC_RX_ENDPOINT_DATA) {
        out = recover_data(hdl, cause);
    }
    if (out == REC_DONE && (stopped & CDC_RX_ENDPOINT_NOTIFICATION)) {
        recover_notification(hdl, cause);
    }
    return out;
}

/* ---- link task ---------------------------------------------------------- */

static void run_link(cdc_acm_dev_hdl_t hdl, bool *error_reopen)
{
    TickType_t last_dtr = xTaskGetTickCount();
    while (true) {
        link_evt_t evt;
        if (xQueueReceive(s.evq, &evt, pdMS_TO_TICKS(HEALTH_CHECK_MS)) ==
            pdTRUE) {
            if (evt.type == EVT_DISCONNECTED) {
                s.stats.disconnects++;
                ESP_LOGW(TAG, "radio left the bus (USB reset / unplug)");
                return;
            }
            s.stats.errors++;
            /* Let the transfer callback return before endpoint commands. */
            vTaskDelay(pdMS_TO_TICKS(CALLBACK_SETTLE_MS));
            if (disconnect_pending()) {
                continue; /* the disconnect wins */
            }
            if (recover_link(hdl, evt.error) == REC_REOPEN) {
                s.stats.full_reopens++;
                *error_reopen = true;
                return;
            }
            continue;
        }

        /* Quiet second: catch an endpoint that stopped without an event. */
        if (recover_link(hdl, -1) == REC_REOPEN) {
            s.stats.full_reopens++;
            *error_reopen = true;
            return;
        }
#if CONFIG_QBK_DTR_REFRESH_MS > 0
        if (xTaskGetTickCount() - last_dtr >=
            pdMS_TO_TICKS(CONFIG_QBK_DTR_REFRESH_MS)) {
            last_dtr = xTaskGetTickCount();
            if (assert_dtr(hdl) != ESP_OK) {
                ESP_LOGD(TAG, "DTR refresh failed (radio transmitting?)");
            }
        }
#else
        (void)last_dtr;
#endif
    }
}

static void usb_link_task(void *arg)
{
    (void)arg;
    uint32_t reopen_delay = REOPEN_MIN_MS;
    bool announced = false;

    while (true) {
        cdc_acm_dev_hdl_t hdl = NULL;
        xQueueReset(s.evq); /* before opening, never after */
        if (!announced) {
            ESP_LOGI(TAG, "waiting for the radio (%04x:%04x)", RADIO_VID,
                     RADIO_PID);
            announced = true;
        }
        if (open_radio(&hdl) != ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(REOPEN_MIN_MS));
            continue;
        }
        announced = false;
        s.notif_disabled = false;

        uint16_t vid = 0, pid = 0;
        cdc_rx_get_device_id(hdl, &vid, &pid);
        s.stats.vid = vid;
        s.stats.pid = pid;

        /* The radio ignores the rate; some CDC stacks want a line coding
         * before they pass data, so set one and do not mind a refusal. */
        const cdc_acm_line_coding_t lc = {
            .dwDTERate = 9600, .bCharFormat = 0, .bParityType = 0,
            .bDataBits = 8,
        };
        esp_err_t err = cdc_acm_host_line_coding_set(hdl, &lc);
        if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
            ESP_LOGW(TAG, "line coding refused: %s", esp_err_to_name(err));
        }
        err = assert_dtr(hdl);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "DTR not set: %s", esp_err_to_name(err));
        }

        s.stats.opens++;
        ESP_LOGI(TAG, "radio open %04x:%04x%s (open #%lu)", vid, pid,
                 (vid == RADIO_VID && pid == RADIO_PID) ? ""
                                                        : " [generic CDC]",
                 (unsigned long)s.stats.opens);
        set_handle(hdl);
        bridge_set_usb_open(s.bridge, true);

        TickType_t opened = xTaskGetTickCount();
        bool error_reopen = false;
        run_link(hdl, &error_reopen);

        bridge_set_usb_open(s.bridge, false);
        set_handle(NULL); /* waits out a tx in progress */
        vTaskDelay(pdMS_TO_TICKS(CALLBACK_SETTLE_MS));
        err = cdc_acm_host_close(hdl);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "close: %s", esp_err_to_name(err));
        }

        /* Back off only when errors (not unplugs) keep killing young links. */
        uint32_t delay = REOPEN_MIN_MS;
        if (error_reopen) {
            uint32_t up = pdTICKS_TO_MS(xTaskGetTickCount() - opened);
            if (up >= REOPEN_STABLE_MS) {
                reopen_delay = REOPEN_MIN_MS;
            }
            delay = reopen_delay;
            if (up < REOPEN_STABLE_MS && reopen_delay < REOPEN_MAX_MS) {
                reopen_delay *= 2;
            }
        } else {
            reopen_delay = REOPEN_MIN_MS;
        }
        vTaskDelay(pdMS_TO_TICKS(delay));
    }
}

/* ---- bridge op ---------------------------------------------------------- */

int usb_link_op_tx(void *ctx, const uint8_t *data, size_t len)
{
    (void)ctx;
    int rc = -1;
    xSemaphoreTake(s.hdl_mux, portMAX_DELAY);
    if (s.hdl != NULL) {
        esp_err_t err = cdc_acm_host_data_tx_blocking(s.hdl, data, len,
                                                      TX_TIMEOUT_MS);
        rc = err == ESP_OK ? 0 : -1;
    }
    xSemaphoreGive(s.hdl_mux);
    return rc;
}

void usb_link_get_stats(usb_link_stats_t *out)
{
    *out = s.stats; /* diagnostics only: unsynchronised read */
}

esp_err_t usb_link_start(bridge_t *bridge)
{
    s.bridge = bridge;
    s.evq = xQueueCreate(8, sizeof(link_evt_t));
    s.hdl_mux = xSemaphoreCreateMutex();
    if (s.evq == NULL || s.hdl_mux == NULL) {
        return ESP_ERR_NO_MEM;
    }

    const usb_host_config_t host_cfg = {
        .skip_phy_setup = false,
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
    };
    ESP_RETURN_ON_ERROR(usb_host_install(&host_cfg), TAG, "host install");
    if (xTaskCreate(usb_host_task, "usb_host", 4096, NULL, 12, NULL) !=
        pdTRUE) {
        return ESP_ERR_NO_MEM;
    }
    ESP_RETURN_ON_ERROR(cdc_acm_host_install(NULL), TAG, "cdc install");
    if (xTaskCreate(usb_link_task, "usb_link", 4096, NULL, 10, NULL) !=
        pdTRUE) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
