/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "led.h"

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define LED_GPIO 21
#define SLOT_MS  50
#define CYCLE    40 /* 2 s */

static void set(bool on)
{
    gpio_set_level(LED_GPIO, on ? 0 : 1);
}

void led_off(void)
{
    set(false);
}

static void led_task(void *arg)
{
    bridge_t *b = arg;
    uint32_t slot = 0, seen_bytes = 0;
    while (true) {
        bool usb = atomic_load(&b->usb_open);
        bool ble = atomic_load(&b->ble_connected);
        uint32_t bytes = b->stats.bytes_from_radio + b->stats.frames_to_radio;
        bool traffic = bytes != seen_bytes;
        seen_bytes = bytes;

        bool on;
        if (usb && ble) {
            on = !traffic;                       /* solid, dips on traffic */
        } else if (ble) {
            on = slot < 10;                      /* 0.5 s flash            */
        } else if (usb) {
            on = slot < 2 || (slot >= 5 && slot < 7); /* double flash      */
        } else {
            on = slot < 1;                       /* 50 ms blip             */
        }
        set(on);
        slot = (slot + 1) % CYCLE;
        vTaskDelay(pdMS_TO_TICKS(SLOT_MS));
    }
}

void led_start(bridge_t *bridge)
{
    const gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << LED_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&cfg);
    set(false);
    xTaskCreate(led_task, "led", 2048, bridge, 2, NULL);
}
