idf_component_register(
    SRCS "app_main.c" "usb_link.c" "cdc_rx_recovery.c" "ble_link.c"
         "led.c" "power.c" "acars_hub.c" "wifi_web.c" "timepos.c"
    INCLUDE_DIRS "."
    REQUIRES kiss_core
    PRIV_REQUIRES usb bt nvs_flash esp_timer esp_adc driver esp_system
                  esp_wifi esp_netif esp_event esp_http_server lwip
                  esp_app_format
    EMBED_TXTFILES "web/index.html"
)
