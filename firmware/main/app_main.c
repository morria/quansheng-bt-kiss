/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Quansheng UV-K6 V3 (F4HWN Fusion, KISS TNC app) <-> BLE KISS TNC bridge
 * for the Seeed Studio XIAO ESP32S3.
 *
 *   radio USB-C (CDC-ACM device) <--USB host--> ESP32-S3 <--BLE--> iPhone
 */
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#include "acars_hub.h"
#include "ble_link.h"
#include "chunker.h"
#include "bridge.h"
#include "led.h"
#include "power.h"
#include "textcmd.h"
#include "timepos.h"
#include "usb_link.h"
#include "wifi_web.h"

static const char *TAG = "app";
static bridge_t s_bridge;

static uint32_t op_now_ms(void *ctx)
{
    (void)ctx;
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void log_stats(void)
{
    const bridge_stats_t *st = &s_bridge.stats;
    usb_link_stats_t u;
    usb_link_get_stats(&u);
    ESP_LOGI(TAG,
             "usb=%d ble=%d sub=%d mtu=%u | radio->phone %lu fr %lu B "
             "(%lu B unsent, %lu B lost) | phone->radio %lu/%lu fr "
             "(drop full %lu usb %lu bad %lu) | usb opens %lu disc %lu "
             "err %lu recov %lu reopen %lu | held %u (kept %lu sent %lu "
             "full %lu old %lu) | batt %lu mV",
             atomic_load(&s_bridge.usb_open),
             atomic_load(&s_bridge.ble_connected),
             atomic_load(&s_bridge.ble_subscribed),
             (unsigned)atomic_load(&s_bridge.mtu),
             (unsigned long)st->frames_from_radio,
             (unsigned long)st->bytes_from_radio,
             (unsigned long)st->bytes_discarded,
             (unsigned long)ring_dropped(&s_bridge.to_ble),
             (unsigned long)st->frames_to_radio,
             (unsigned long)st->frames_from_phone,
             (unsigned long)st->frames_dropped_full,
             (unsigned long)st->frames_dropped_usb,
             (unsigned long)st->phone_bad_frames,
             (unsigned long)u.opens, (unsigned long)u.disconnects,
             (unsigned long)u.errors, (unsigned long)u.recoveries,
             (unsigned long)u.full_reopens,
             bridge_backlog_frames(&s_bridge),
             (unsigned long)st->backlog_stored,
             (unsigned long)st->backlog_replayed,
             (unsigned long)st->backlog_evicted,
             (unsigned long)st->backlog_expired,
             (unsigned long)power_battery_mv());
}

#if CONFIG_QBK_ACARS
/* ---- text commands from the phone (BLE UART service) --------------------
 * The NimBLE host task only assembles lines and queues them; the bridge task
 * runs them (the position goes to NVS, which wants a real stack) and sends
 * the reply between ACARS lines, so the two never interleave. */
#define CMDQ_LEN 4
#define CMD_TOO_LONG "\x01" /* queued in place of a line that was too long */

static textcmd_line_t s_cmd_line;            /* NimBLE host task only */
static portMUX_TYPE s_cmdq_mux = portMUX_INITIALIZER_UNLOCKED;
static char s_cmdq[CMDQ_LEN][TEXTCMD_LINE_MAX + 1];
static uint8_t s_cmdq_head, s_cmdq_count;    /* guarded by s_cmdq_mux */

static void cmdq_put(const char *line)
{
    portENTER_CRITICAL(&s_cmdq_mux);
    if (s_cmdq_count < CMDQ_LEN) {
        uint8_t i = (uint8_t)((s_cmdq_head + s_cmdq_count) % CMDQ_LEN);
        strlcpy(s_cmdq[i], line, sizeof s_cmdq[i]);
        s_cmdq_count++;
    }                                        /* full: the line is dropped */
    portEXIT_CRITICAL(&s_cmdq_mux);
}

static bool cmdq_get(char *out, size_t cap)
{
    bool got = false;
    portENTER_CRITICAL(&s_cmdq_mux);
    if (s_cmdq_count > 0) {
        strlcpy(out, s_cmdq[s_cmdq_head], cap);
        s_cmdq_head = (uint8_t)((s_cmdq_head + 1) % CMDQ_LEN);
        s_cmdq_count--;
        got = true;
    }
    portEXIT_CRITICAL(&s_cmdq_mux);
    return got;
}

/* ble_link text_rx callback: NimBLE host task. */
static void on_text_rx(const uint8_t *data, size_t len)
{
    if (len == 0) {
        textcmd_line_init(&s_cmd_line);      /* the phone disconnected */
        return;
    }
    for (size_t i = 0; i < len; i++) {
        textcmd_line_result_t r = textcmd_line_feed(&s_cmd_line, data[i]);
        if (r == TEXTCMD_LINE_READY) {
            cmdq_put(s_cmd_line.buf);
        } else if (r == TEXTCMD_LINE_TOO_LONG) {
            cmdq_put(CMD_TOO_LONG);
        }
    }
}

/* The reply to every command that worked: one line of key=value state. */
static size_t state_line(char *out, size_t cap)
{
    timepos_status_t t;
    timepos_get(&t);
    usb_link_stats_t u;
    usb_link_get_stats(&u);
    const bridge_stats_t *st = &s_bridge.stats;
    bool usb = atomic_load(&s_bridge.usb_open);
    char batt[28];
#if CONFIG_QBK_BATTERY_ADC
    uint32_t mv = power_battery_mv();
    snprintf(batt, sizeof batt, "batt=%u mv=%lu",
             (unsigned)power_lipo_percent(mv), (unsigned long)mv);
#else
    strlcpy(batt, "batt=? mv=0", sizeof batt); /* no sense divider fitted */
#endif
    int n = snprintf(
        out, cap,
        "OK clock=%s age=%lu utc=%lld pos=%s feed=%s radio=%s feeding=%d "
        "sent=%lu usb=%04x:%04x kiss=%d rx=%lu tx=%lu %s up=%lu fw=%.24s\r\n",
        t.src == TIMEPOS_SNTP ? "sntp" : t.src == TIMEPOS_PHONE ? "phone"
                                                               : "unset",
        (unsigned long)t.set_age_s, (long long)t.unix_s,
        t.pos_set ? "set" : "unset", t.feed_on ? "on" : "off",
        !usb ? "none" : t.radio_takes_it ? "fed" : "other", t.feeding ? 1 : 0,
        (unsigned long)t.sentences, usb ? u.vid : 0, usb ? u.pid : 0,
        atomic_load(&s_bridge.ble_subscribed) ? 1 : 0,
        (unsigned long)st->frames_from_radio,
        (unsigned long)st->frames_to_radio, batt,
        (unsigned long)(esp_timer_get_time() / 1000000),
        esp_app_get_description()->version);
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

static size_t err_line(char *out, size_t cap, const char *why)
{
    int n = snprintf(out, cap, "ERR %s\r\n", why);
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

/* Run one command line; write its reply (CR LF ended) to out. Bridge task. */
static size_t run_command(const char *line, char *out, size_t cap)
{
    if (strcmp(line, CMD_TOO_LONG) == 0) {
        return err_line(out, cap, "line too long");
    }
    textcmd_t c;
    textcmd_err_t e = textcmd_parse(line, &c);
    if (e != TEXTCMD_OK) {
        return err_line(out, cap, textcmd_err_text(e));
    }
    switch (c.kind) {
    case TEXTCMD_SET: {
        /* A fresh SNTP sync keeps the clock; that is not an error. Only a
         * clock that is still unset afterwards means the time was refused. */
        timepos_set_time_ms(c.set.unix_ms, TIMEPOS_PHONE);
        timepos_status_t t;
        timepos_get(&t);
        if (t.src == TIMEPOS_NONE) {
            return err_line(out, cap, "time refused (before 2025)");
        }
        if (timepos_set_position(c.set.lat_e7, c.set.lon_e7, c.set.alt_dm) !=
            ESP_OK) {
            return err_line(out, cap, "position not stored");
        }
        timepos_set_feed(true);
        break;
    }
    case TEXTCMD_FEED:
        timepos_set_feed(c.feed_on);
        break;
    case TEXTCMD_CLEAR:
        if (timepos_clear_position() != ESP_OK) {
            return err_line(out, cap, "position not cleared");
        }
        break;
    case TEXTCMD_STATUS:
        break;
    }
    return state_line(out, cap);
}

/* Bridge task: run queued commands, send new ACARS messages as text lines to
 * a BLE terminal, and keep Wi-Fi off while a KISS app is using the bridge. */
static bool acars_poll(void)
{
    static uint32_t cursor;
    static bool was_subscribed;
    static char line[ACARS_LINE_MAX];
    static size_t line_len, line_off;

    bool kiss_app = atomic_load(&s_bridge.ble_subscribed);
    /* ...unless a radio is waiting for the time, which only the page, a SET
     * command or SNTP can give it. */
    bool wifi_on = !kiss_app || timepos_wants_time();
    if (wifi_web_enabled() != wifi_on) {
        wifi_web_set_enabled(wifi_on);
    }

    bool sub = ble_link_text_subscribed();
    if (sub && !was_subscribed) {
        cursor = acars_hub_last_seq();   /* only messages from now on */
        line_len = line_off = 0;
    }
    was_subscribed = sub;
    if (!sub) {
        /* A command works without a subscription; its reply has nowhere
         * to go. */
        char cmd[TEXTCMD_LINE_MAX + 1];
        if (cmdq_get(cmd, sizeof cmd)) {
            run_command(cmd, line, sizeof line);
            return true;
        }
        return false;
    }
    if (line_off >= line_len) {
        char cmd[TEXTCMD_LINE_MAX + 1];
        if (cmdq_get(cmd, sizeof cmd)) {
            line_len = run_command(cmd, line, sizeof line);
        } else {
            static acars_msg_t msg;
            if (!acars_hub_next(cursor, &msg)) {
                return false;
            }
            cursor = msg.seq;
            line_len = acars_line(&msg, line, sizeof line);
        }
        line_off = 0;
    }
    size_t chunk = chunk_size_for_mtu((uint16_t)atomic_load(&s_bridge.mtu));
    size_t n = chunk_len_at(line_len, chunk, line_off);
    if (ble_link_text_notify((const uint8_t *)line + line_off, n) != 0) {
        return false;                    /* retried on the next poll */
    }
    line_off += n;
    return true;
}
#endif

static void bridge_task(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    uint32_t last_log = 0;
    while (true) {
        bool did = bridge_poll(&s_bridge);
#if CONFIG_QBK_ACARS
        did |= acars_poll();
#endif
        esp_task_wdt_reset();
        uint32_t t = op_now_ms(NULL);
        if (t - last_log >= 15000) {
            last_log = t;
            log_stats();
        }
        /* 1200 bd is slow: 2 ms when moving, 10 ms when idle. */
        vTaskDelay(pdMS_TO_TICKS(did ? 2 : 10));
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    const bridge_ops_t ops = {
        .usb_tx = usb_link_op_tx,
        .ble_notify = ble_link_op_notify,
        .now_ms = op_now_ms,
        .aux_frame = timepos_aux_frame,
    };
    const bridge_cfg_t cfg = {
#if CONFIG_QBK_TX_PACING
        .pace_tx = true,
        .tx_margin_ms = CONFIG_QBK_TX_MARGIN_MS,
#else
        .pace_tx = false,
#endif
#if CONFIG_QBK_BACKLOG
        .backlog = true,
        .backlog_max_age_ms = CONFIG_QBK_BACKLOG_MAX_AGE_MIN * 60u * 1000u,
#endif
    };
    bridge_init(&s_bridge, &ops, &cfg);

    led_start(&s_bridge);
    timepos_init();
#if CONFIG_QBK_ACARS
    acars_hub_init();
    textcmd_line_init(&s_cmd_line);
    ble_link_set_text_rx(on_text_rx);
#endif
    ESP_ERROR_CHECK(ble_link_start(&s_bridge));
    ESP_ERROR_CHECK(usb_link_start(&s_bridge));
    power_start(&s_bridge);
#if CONFIG_QBK_ACARS
    /* Not fatal: the KISS bridge works without the web page. */
    ESP_ERROR_CHECK_WITHOUT_ABORT(wifi_web_start(&s_bridge));
#endif

    ESP_LOGI(TAG, "\"%s\" up (reset reason %d)", CONFIG_QBK_BLE_NAME,
             (int)esp_reset_reason());
    xTaskCreate(bridge_task, "bridge", 6144, NULL, 9, NULL);
}
