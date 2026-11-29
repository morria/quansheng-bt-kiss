/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wifi_web.h"

#include "sdkconfig.h"

#if CONFIG_QBK_ACARS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "sdkconfig.h"

#include "acars_hub.h"
#include "usb_link.h"

static const char *TAG = "wifi_web";

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

static bridge_t *s_bridge;
static bool s_enabled;
static bool s_started;
static bool s_sta_configured;
static char s_sta_ip[16] = "";

/* ---- HTTP --------------------------------------------------------------- */

static esp_err_t get_index(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, index_html_start,
                           index_html_end - index_html_start);
}

static esp_err_t get_messages(httpd_req_t *req)
{
    uint32_t since = 0;
    char query[32], val[12];
    if (httpd_req_get_url_query_str(req, query, sizeof query) == ESP_OK &&
        httpd_query_key_value(query, "since", val, sizeof val) == ESP_OK) {
        since = (uint32_t)strtoul(val, NULL, 10);
    }

    /* One message at a time, chunked: no large buffer, any backlog size. */
    acars_msg_t *msg = malloc(sizeof *msg);
    char *json = malloc(ACARS_JSON_MAX);
    if (msg == NULL || json == NULL) {
        free(msg);
        free(json);
        return httpd_resp_send_500(req);
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    char head[64];
    int n = snprintf(head, sizeof head, "{\"now\":%lu,\"messages\":[",
                     (unsigned long)(esp_timer_get_time() / 1000));
    esp_err_t err = httpd_resp_send_chunk(req, head, n);
    bool first = true;
    while (err == ESP_OK && acars_hub_next(since, msg)) {
        since = msg->seq;
        size_t len = acars_json(msg, json, ACARS_JSON_MAX);
        if (len == 0) {
            continue;
        }
        if (!first) {
            err = httpd_resp_send_chunk(req, ",", 1);
        }
        first = false;
        if (err == ESP_OK) {
            err = httpd_resp_send_chunk(req, json, len);
        }
    }
    if (err == ESP_OK) {
        err = httpd_resp_send_chunk(req, "]}", 2);
    }
    if (err == ESP_OK) {
        err = httpd_resp_send_chunk(req, NULL, 0);
    }
    free(msg);
    free(json);
    return err;
}

static esp_err_t get_status(httpd_req_t *req)
{
    usb_link_stats_t u;
    usb_link_get_stats(&u);
    char out[320];
    int n = snprintf(
        out, sizeof out,
        "{\"now\":%lu,\"radio\":%s,\"usb_id\":\"%04x:%04x\",\"usb_opens\":%lu,"
        "\"usb_errors\":%lu,\"usb_recoveries\":%lu,\"bytes_from_radio\":%lu,"
        "\"acars_last_seq\":%lu,\"acars_rejected\":%lu,\"kiss_frames\":%lu,"
        "\"sta_ip\":\"%s\"}",
        (unsigned long)(esp_timer_get_time() / 1000),
        atomic_load(&s_bridge->usb_open) ? "true" : "false", u.vid, u.pid,
        (unsigned long)u.opens, (unsigned long)u.errors,
        (unsigned long)u.recoveries,
        (unsigned long)s_bridge->stats.bytes_from_radio,
        (unsigned long)acars_hub_last_seq(),
        (unsigned long)acars_hub_rejected(),
        (unsigned long)s_bridge->stats.frames_from_radio, s_sta_ip);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, out, n);
}

static esp_err_t start_http(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_open_sockets = 4;
    cfg.lru_purge_enable = true;
    cfg.stack_size = 6144;
    httpd_handle_t server = NULL;
    ESP_RETURN_ON_ERROR(httpd_start(&server, &cfg), TAG, "httpd");
    static const httpd_uri_t routes[] = {
        { .uri = "/", .method = HTTP_GET, .handler = get_index },
        { .uri = "/api/messages", .method = HTTP_GET,
          .handler = get_messages },
        { .uri = "/api/status", .method = HTTP_GET, .handler = get_status },
    };
    for (size_t i = 0; i < sizeof routes / sizeof routes[0]; i++) {
        httpd_register_uri_handler(server, &routes[i]);
    }
    return ESP_OK;
}

/* ---- Wi-Fi -------------------------------------------------------------- */

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_sta_ip[0] = '\0';
        if (s_enabled) {
            esp_wifi_connect(); /* keep trying while the radio is on */
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        snprintf(s_sta_ip, sizeof s_sta_ip, IPSTR, IP2STR(&e->ip_info.ip));
        ESP_LOGI(TAG, "joined %s: http://%s/", CONFIG_QBK_WIFI_STA_SSID,
                 s_sta_ip);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(TAG, "a device joined the access point");
    }
}

void wifi_web_set_enabled(bool on)
{
    if (!s_started || on == s_enabled) {
        return;
    }
    s_enabled = on;
    esp_err_t err = on ? esp_wifi_start() : esp_wifi_stop();
    ESP_LOGI(TAG, "Wi-Fi %s%s", on ? "on" : "off",
             err == ESP_OK ? "" : " (failed)");
}

bool wifi_web_enabled(void)
{
    return s_enabled;
}

esp_err_t wifi_web_start(bridge_t *bridge)
{
    s_bridge = bridge;
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "wifi init");
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);

    wifi_config_t ap = { 0 };
    strlcpy((char *)ap.ap.ssid, CONFIG_QBK_WIFI_AP_SSID, sizeof ap.ap.ssid);
    ap.ap.ssid_len = (uint8_t)strlen((char *)ap.ap.ssid);
    ap.ap.channel = 1;
    ap.ap.max_connection = 3;
    if (strlen(CONFIG_QBK_WIFI_AP_PASSWORD) >= 8) {
        strlcpy((char *)ap.ap.password, CONFIG_QBK_WIFI_AP_PASSWORD,
                sizeof ap.ap.password);
        ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        ap.ap.authmode = WIFI_AUTH_OPEN;
    }

    s_sta_configured = strlen(CONFIG_QBK_WIFI_STA_SSID) > 0;
    if (s_sta_configured) {
        esp_netif_create_default_wifi_sta();
        wifi_config_t sta = { 0 };
        strlcpy((char *)sta.sta.ssid, CONFIG_QBK_WIFI_STA_SSID,
                sizeof sta.sta.ssid);
        strlcpy((char *)sta.sta.password, CONFIG_QBK_WIFI_STA_PASSWORD,
                sizeof sta.sta.password);
        ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_APSTA), TAG, "mode");
        ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &sta), TAG,
                            "sta config");
    } else {
        ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_AP), TAG, "mode");
    }
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &ap), TAG,
                        "ap config");
    /* Modem sleep is required for Wi-Fi and BLE to share the one radio. */
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);

    ESP_RETURN_ON_ERROR(start_http(), TAG, "http");
    s_started = true;
    wifi_web_set_enabled(true);
    ESP_LOGI(TAG, "access point \"%s\" (%s): http://192.168.4.1/",
             CONFIG_QBK_WIFI_AP_SSID,
             ap.ap.authmode == WIFI_AUTH_OPEN ? "open" : "WPA2");
    return ESP_OK;
}

#else /* !CONFIG_QBK_ACARS */

esp_err_t wifi_web_start(bridge_t *bridge)
{
    (void)bridge;
    return ESP_OK;
}
void wifi_web_set_enabled(bool on) { (void)on; }
bool wifi_web_enabled(void) { return false; }

#endif
