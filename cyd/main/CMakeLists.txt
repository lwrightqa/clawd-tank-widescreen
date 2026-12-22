idf_component_register(
    SRCS "main.c" "display.c" "touch.c" "ui.c" "buddy_ble.c" "buddy_proto.c"
    INCLUDE_DIRS "."
    REQUIRES esp_lcd driver nvs_flash bt esp_timer esp_hw_support json
)
