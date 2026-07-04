configure_file(
    "${CMAKE_CURRENT_LIST_DIR}/config/wifi_config.h.inc"
    "${CMAKE_CURRENT_LIST_DIR}/config/generated_config.h"
    @ONLY
)

set(AP_DEFAULT_PASSWORD "openair123" CACHE STRING "Default AP password")
set(AP_DEFAULT_SSID_SUFFIX_SOURCE "mac" CACHE STRING "Default AP SSID suffix source")

idf_component_register(SRCS "auranode_main.c" "scd41.c" "display.c"
                           "display_pages.c" "lifecycle.c" "wifi_manager.c"
                           "mdns_manager.c" "nvs_config.c" "system_commands.c"
                           "web_server.c" "uplink_task.c"
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_driver_i2c nixy4__u8g2 esp_timer
                                esp_wifi esp_netif esp_event nvs_flash
                                mdns efuse esp_http_server mqtt)
