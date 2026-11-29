idf_component_register(
    SRCS "app_main.c" "usb_link.c" "cdc_rx_recovery.c" "ble_link.c"
         "led.c" "power.c"
    INCLUDE_DIRS "."
    REQUIRES kiss_core
    PRIV_REQUIRES usb bt nvs_flash esp_timer esp_adc driver esp_system
)
