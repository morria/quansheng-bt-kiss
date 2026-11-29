/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Quansheng UV-K6 V3 (F4HWN Fusion, KISS TNC app) <-> BLE KISS TNC bridge
 * for the Seeed Studio XIAO ESP32S3.
 *
 *   radio USB-C (CDC-ACM device) <--USB host--> ESP32-S3 <--BLE--> iPhone
 */
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#include "ble_link.h"
#include "bridge.h"
#include "led.h"
#include "power.h"
#include "usb_link.h"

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
             "err %lu recov %lu reopen %lu | batt %lu mV",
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
             (unsigned long)power_battery_mv());
}

static void bridge_task(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    uint32_t last_log = 0;
    while (true) {
        bool did = bridge_poll(&s_bridge);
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
    };
    const bridge_cfg_t cfg = {
#if CONFIG_QBK_TX_PACING
        .pace_tx = true,
        .tx_margin_ms = CONFIG_QBK_TX_MARGIN_MS,
#else
        .pace_tx = false,
#endif
    };
    bridge_init(&s_bridge, &ops, &cfg);

    led_start(&s_bridge);
    ESP_ERROR_CHECK(ble_link_start(&s_bridge));
    ESP_ERROR_CHECK(usb_link_start(&s_bridge));
    power_start(&s_bridge);

    ESP_LOGI(TAG, "\"%s\" up (reset reason %d)", CONFIG_QBK_BLE_NAME,
             (int)esp_reset_reason());
    xTaskCreate(bridge_task, "bridge", 6144, NULL, 9, NULL);
}
