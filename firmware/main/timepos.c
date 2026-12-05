/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "timepos.h"

#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "esp_log.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"
#include "sdkconfig.h"

#include "kiss.h"
#include "nmea_build.h"
#include "usb_link.h"

static const char *TAG = "timepos";

#define DM1701_VID      0x1FC9  /* RadioFoundry on the STM32 radios, */
#define DM1701_PID      0x0094  /*   USB serial mode                 */
#define SEND_PERIOD_MS  1000    /* the radio counts a fix fresh for 60 s */
#define MIN_UNIX_S      1735689600LL /* 2025-01-01: older is not a real clock */
#define SNTP_FRESH_S    (24 * 3600)  /* a phone may replace SNTP after this  */
#define KISS_CMD_SETHW  0x06
#define KISS_TAG_NMEA   'N'

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static nmea_pos_t s_pos;
static bool s_pos_set;            /* set from the phone, never compiled in */
static bool s_feed_on;
static timepos_src_t s_src;
static int64_t s_set_at_us;         /* esp_timer time of the last set */
static uint32_t s_sentences;

/* bridge task only */
static int64_t s_next_us;
static bool s_gga_due;

static int64_t now_unix_s(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec;
}

static bool radio_takes_it(void)
{
#if CONFIG_QBK_POSITION_FEED_ANY_RADIO
    return true;
#else
    usb_link_stats_t u;
    usb_link_get_stats(&u);
    return u.vid == DM1701_VID && u.pid == DM1701_PID;
#endif
}

void timepos_init(void)
{
    int32_t lat = 0, lon = 0, alt = 0;
    uint8_t feed = 1;
    bool have = false;
    nvs_handle_t h;
    if (nvs_open("qbk", NVS_READONLY, &h) == ESP_OK) {
        have = nvs_get_i32(h, "lat_e7", &lat) == ESP_OK &&
               nvs_get_i32(h, "lon_e7", &lon) == ESP_OK &&
               nvs_get_i32(h, "alt_dm", &alt) == ESP_OK;
        nvs_get_u8(h, "feed", &feed);
        nvs_close(h);
    }
    s_pos = have ? (nmea_pos_t){ lat, lon, alt } : (nmea_pos_t){ 0, 0, 0 };
    s_pos_set = have;
    s_feed_on = feed != 0;
    /* The position itself is not logged. */
    ESP_LOGI(TAG, "position %s, feed %s", have ? "stored" : "not set",
             s_feed_on ? "on" : "off");
}

bool timepos_set_time_ms(int64_t unix_ms, timepos_src_t src)
{
    int64_t s = unix_ms / 1000;
    if (s < MIN_UNIX_S || src == TIMEPOS_NONE) {
        return false;
    }
    int64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&s_mux);
    bool keep_sntp = src == TIMEPOS_PHONE && s_src == TIMEPOS_SNTP &&
                     now_us - s_set_at_us < SNTP_FRESH_S * 1000000LL;
    portEXIT_CRITICAL(&s_mux);
    if (keep_sntp) {
        return false;
    }
    if (src == TIMEPOS_PHONE) {
        /* SNTP sets the system clock itself; the phone's time is ours to set */
        struct timeval tv = { .tv_sec = (time_t)s,
                              .tv_usec = (suseconds_t)(unix_ms % 1000) * 1000 };
        settimeofday(&tv, NULL);
    }
    portENTER_CRITICAL(&s_mux);
    bool first = s_src == TIMEPOS_NONE;
    s_src = src;
    s_set_at_us = now_us;
    portEXIT_CRITICAL(&s_mux);
    if (first) {
        ESP_LOGI(TAG, "clock set from %s",
                 src == TIMEPOS_SNTP ? "SNTP" : "the phone");
    }
    return true;
}

static void on_sntp_sync(struct timeval *tv)
{
    timepos_set_time_ms((int64_t)tv->tv_sec * 1000 + tv->tv_usec / 1000,
                        TIMEPOS_SNTP);
}

void timepos_sntp_start(void)
{
    if (esp_sntp_enabled()) {
        return;
    }
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    sntp_set_time_sync_notification_cb(on_sntp_sync);
    esp_sntp_init();
    ESP_LOGI(TAG, "SNTP started");
}

esp_err_t timepos_set_position(int32_t lat_e7, int32_t lon_e7, int32_t alt_dm)
{
    if (lat_e7 < -900000000 || lat_e7 > 900000000 ||
        lon_e7 < -1800000000 || lon_e7 > 1800000000 ||
        alt_dm < -5000 || alt_dm > 100000) {
        return ESP_ERR_INVALID_ARG;
    }
    portENTER_CRITICAL(&s_mux);
    s_pos = (nmea_pos_t){ lat_e7, lon_e7, alt_dm };
    s_pos_set = true;
    portEXIT_CRITICAL(&s_mux);
    nvs_handle_t h;
    esp_err_t err = nvs_open("qbk", NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    nvs_set_i32(h, "lat_e7", lat_e7);
    nvs_set_i32(h, "lon_e7", lon_e7);
    nvs_set_i32(h, "alt_dm", alt_dm);
    err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t timepos_clear_position(void)
{
    portENTER_CRITICAL(&s_mux);
    s_pos = (nmea_pos_t){ 0, 0, 0 };
    s_pos_set = false;
    portEXIT_CRITICAL(&s_mux);
    nvs_handle_t h;
    esp_err_t err = nvs_open("qbk", NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    nvs_erase_key(h, "lat_e7");
    nvs_erase_key(h, "lon_e7");
    nvs_erase_key(h, "alt_dm");
    err = nvs_commit(h);
    nvs_close(h);
    return err;
}

void timepos_set_feed(bool on)
{
    s_feed_on = on;
    nvs_handle_t h;
    if (nvs_open("qbk", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "feed", on ? 1 : 0);
        nvs_commit(h);
        nvs_close(h);
    }
}

bool timepos_wants_time(void)
{
    return s_feed_on && s_src == TIMEPOS_NONE && radio_takes_it();
}

void timepos_get(timepos_status_t *out)
{
    memset(out, 0, sizeof *out);
    int64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&s_mux);
    out->src = s_src;
    out->set_age_s = s_src == TIMEPOS_NONE
                         ? 0 : (uint32_t)((now_us - s_set_at_us) / 1000000);
    out->pos_set = s_pos_set;
    out->lat_e7 = s_pos.lat_e7;
    out->lon_e7 = s_pos.lon_e7;
    out->alt_dm = s_pos.alt_dm;
    out->sentences = s_sentences;
    portEXIT_CRITICAL(&s_mux);
    out->unix_s = out->src == TIMEPOS_NONE ? 0 : now_unix_s();
    out->feed_on = s_feed_on;
    out->radio_takes_it = radio_takes_it();
    out->feeding = out->feed_on && out->radio_takes_it && out->pos_set &&
                   out->src != TIMEPOS_NONE;
    if (out->pos_set) {
        maidenhead_from_pos(out->lat_e7, out->lon_e7, out->grid);
    }
}

size_t timepos_aux_frame(void *ctx, uint8_t *out, size_t cap)
{
    (void)ctx;
    /* Called on every idle poll of the bridge task: the clock check first. */
    int64_t now_us = esp_timer_get_time();
    if (!s_gga_due && now_us < s_next_us) {
        return 0;
    }
    if (!s_feed_on || s_src == TIMEPOS_NONE || !s_pos_set ||
        !radio_takes_it()) {
        s_gga_due = false;
        s_next_us = now_us + SEND_PERIOD_MS * 1000;
        return 0;      /* never a sentence with an unset clock or position */
    }

    nmea_utc_t t;
    nmea_utc_from_unix(now_unix_s(), &t);
    portENTER_CRITICAL(&s_mux);
    nmea_pos_t pos = s_pos;
    portEXIT_CRITICAL(&s_mux);

    /* frame = SetHardware, 'N', the sentence without CR LF */
    uint8_t frame[2 + NMEA_MAX + 1];
    frame[0] = KISS_CMD_SETHW;
    frame[1] = KISS_TAG_NMEA;
    size_t n = s_gga_due
                   ? nmea_gga((char *)frame + 2, NMEA_MAX + 1, &t, &pos)
                   : nmea_rmc((char *)frame + 2, NMEA_MAX + 1, &t, &pos);
    if (s_gga_due) {
        s_gga_due = false;
    } else {
        s_gga_due = true;           /* GGA follows on the next poll */
        s_next_us = now_us + SEND_PERIOD_MS * 1000;
    }
    if (n == 0) {
        return 0;
    }
    size_t len = kiss_encode(frame, 2 + n, out, cap);
    if (len > 0) {
        portENTER_CRITICAL(&s_mux);
        s_sentences++;
        portEXIT_CRITICAL(&s_mux);
    }
    return len;
}
