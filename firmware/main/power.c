/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "power.h"

#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#include "ble_link.h"
#include "led.h"

#if CONFIG_QBK_BATTERY_ADC
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#endif

static const char *TAG = "power";
static bridge_t *s_bridge;
static uint32_t s_batt_mv;

uint32_t power_battery_mv(void)
{
    return s_batt_mv;
}

uint8_t power_lipo_percent(uint32_t mv)
{
    /* Resting-voltage curve of a single LiPo cell, piecewise linear. Under
     * load (boost converter running) it reads low: a hint, not a gauge. */
    static const struct { uint16_t mv; uint8_t pct; } curve[] = {
        { 4200, 100 }, { 4060, 90 }, { 3980, 80 }, { 3920, 70 },
        { 3870, 60 },  { 3820, 50 }, { 3790, 40 }, { 3770, 30 },
        { 3740, 20 },  { 3680, 10 }, { 3450, 5 },  { 3300, 0 },
    };
    const int n = sizeof curve / sizeof curve[0];
    if (mv >= curve[0].mv) {
        return 100;
    }
    for (int i = 1; i < n; i++) {
        if (mv >= curve[i].mv) {
            uint32_t span = curve[i - 1].mv - curve[i].mv;
            uint32_t pct = curve[i - 1].pct - curve[i].pct;
            return (uint8_t)(curve[i].pct +
                             (mv - curve[i].mv) * pct / span);
        }
    }
    return 0;
}

#if CONFIG_QBK_BATTERY_ADC
static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static adc_channel_t s_chan;

static bool battery_init(void)
{
    adc_unit_t unit;
    if (adc_oneshot_io_to_channel(CONFIG_QBK_BATTERY_GPIO, &unit, &s_chan) !=
            ESP_OK ||
        unit != ADC_UNIT_1) {
        ESP_LOGE(TAG, "GPIO%d is not an ADC1 pin", CONFIG_QBK_BATTERY_GPIO);
        return false;
    }
    const adc_oneshot_unit_init_cfg_t ucfg = { .unit_id = ADC_UNIT_1 };
    if (adc_oneshot_new_unit(&ucfg, &s_adc) != ESP_OK) {
        return false;
    }
    /* 12 dB: full scale ~3.1 V, enough for 4.2 V / 2. */
    const adc_oneshot_chan_cfg_t ccfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    adc_oneshot_config_channel(s_adc, s_chan, &ccfg);
    const adc_cali_curve_fitting_config_t cal = {
        .unit_id = ADC_UNIT_1,
        .chan = s_chan,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_curve_fitting(&cal, &s_cali) != ESP_OK) {
        s_cali = NULL;
        ESP_LOGW(TAG, "no ADC calibration: readings are approximate");
    }
    return true;
}

static void battery_read(void)
{
    int sum = 0, n = 0;
    for (int i = 0; i < 16; i++) {
        int raw, mv;
        if (adc_oneshot_read(s_adc, s_chan, &raw) != ESP_OK) {
            continue;
        }
        if (s_cali != NULL) {
            if (adc_cali_raw_to_voltage(s_cali, raw, &mv) != ESP_OK) {
                continue;
            }
        } else {
            mv = raw * 3100 / 4095;
        }
        sum += mv;
        n++;
    }
    if (n == 0) {
        return;
    }
    s_batt_mv = (uint32_t)(sum / n) * CONFIG_QBK_BATTERY_DIVIDER_X100 / 100;
    ble_link_set_battery(power_lipo_percent(s_batt_mv));
}
#endif /* CONFIG_QBK_BATTERY_ADC */

static void power_task(void *arg)
{
    (void)arg;
#if CONFIG_QBK_BATTERY_ADC
    bool have_batt = battery_init();
#endif
    while (true) {
#if CONFIG_QBK_BATTERY_ADC
        if (have_batt) {
            battery_read();
        }
#endif
#if CONFIG_QBK_IDLE_SLEEP_MIN > 0
        bool busy = atomic_load(&s_bridge->usb_open) ||
                    atomic_load(&s_bridge->ble_connected);
        uint32_t now = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
        uint32_t idle = now - atomic_load(&s_bridge->last_activity_ms);
        if (!busy && idle >= CONFIG_QBK_IDLE_SLEEP_MIN * 60u * 1000u) {
            ESP_LOGW(TAG, "idle %d min with no phone and no radio: deep "
                          "sleep (power-cycle or RESET to wake)",
                     CONFIG_QBK_IDLE_SLEEP_MIN);
            led_off();
            vTaskDelay(pdMS_TO_TICKS(50));
            esp_deep_sleep_start(); /* no wake source configured */
        }
#endif
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}

void power_start(bridge_t *bridge)
{
    s_bridge = bridge;
#if CONFIG_QBK_BATTERY_ADC || CONFIG_QBK_IDLE_SLEEP_MIN > 0
    xTaskCreate(power_task, "power", 3072, NULL, 1, NULL);
#else
    (void)power_task;
    (void)TAG;
#endif
}
