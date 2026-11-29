/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "acars_hub.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "acars";

static acars_parser_t s_parser;      /* USB driver task only */
static acars_store_t s_store;
static SemaphoreHandle_t s_mux;

void acars_hub_init(void)
{
    acars_parser_init(&s_parser);
    acars_store_init(&s_store);
    s_mux = xSemaphoreCreateMutex();
}

static void on_msg(void *ctx, const acars_msg_t *msg)
{
    (void)ctx;
    uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
    xSemaphoreTake(s_mux, portMAX_DELAY);
    uint32_t seq = acars_store_add(&s_store, msg, now);
    xSemaphoreGive(s_mux);
    ESP_LOGI(TAG, "#%lu %s %s %s %c %u B", (unsigned long)seq, msg->reg,
             msg->flight, msg->label, msg->block_id, msg->text_len);
}

void acars_hub_feed(const uint8_t *data, size_t len)
{
    if (s_mux != NULL) {
        acars_parser_feed(&s_parser, data, len, on_msg, NULL);
    }
}

bool acars_hub_next(uint32_t after, acars_msg_t *out)
{
    bool found = false;
    xSemaphoreTake(s_mux, portMAX_DELAY);
    const acars_msg_t *m = acars_store_next(&s_store, after);
    if (m != NULL) {
        *out = *m;
        found = true;
    }
    xSemaphoreGive(s_mux);
    return found;
}

uint32_t acars_hub_last_seq(void)
{
    xSemaphoreTake(s_mux, portMAX_DELAY);
    uint32_t seq = acars_store_last_seq(&s_store);
    xSemaphoreGive(s_mux);
    return seq;
}

uint32_t acars_hub_rejected(void)
{
    return s_parser.rejected;
}
