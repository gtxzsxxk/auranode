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
                           "web_server.c" "uplink_task.c" "string_utils.c"
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_driver_i2c nixy4__u8g2 esp_timer
                                esp_wifi esp_netif esp_event nvs_flash
                                mdns efuse esp_http_server mqtt)

set(WEB_DIR "${CMAKE_CURRENT_LIST_DIR}/web")
set(GZIPPED "${WEB_DIR}/index.html.gz")
set(PLAIN   "${WEB_DIR}/index.html")

add_custom_command(
    OUTPUT ${GZIPPED}
    COMMAND gzip -9 -c ${PLAIN} > ${GZIPPED}
    DEPENDS ${PLAIN}
    COMMENT "Gzipping web app"
)

add_custom_target(web_app_gz DEPENDS ${GZIPPED})
add_dependencies(${COMPONENT_LIB} web_app_gz)

target_add_binary_data(${COMPONENT_LIB} "${GZIPPED}" BINARY)
