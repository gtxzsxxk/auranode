set(AP_DEFAULT_PASSWORD "openair123" CACHE STRING "Default AP password")

configure_file(
    "${CMAKE_CURRENT_LIST_DIR}/config/wifi_config.h.inc"
    "${CMAKE_CURRENT_LIST_DIR}/config/generated_config.h"
    @ONLY
)

idf_component_register(SRCS "auranode_main.c" "scd41.c" "display.c"
                           "display_pages.c" "lifecycle.c" "wifi_manager.c"
                           "mdns_manager.c" "nvs_config.c" "system_commands.c"
                           "web_server.c" "uplink_task.c" "string_utils.c"
                           "cert_manager.c" "config_manager.c"
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_driver_i2c nixy4__u8g2 esp_timer
                                esp_wifi esp_netif esp_event nvs_flash
                                mdns efuse esp_http_server esp_https_server
                                esp_http_client mqtt)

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

# -----------------------------------------------------------------------------
# CA bundle: concatenate all trusted root CA certificates in ./certs/
# -----------------------------------------------------------------------------
set(CA_BUNDLE "${CMAKE_BINARY_DIR}/ca_bundle.pem")
add_custom_command(
    OUTPUT ${CA_BUNDLE}
    COMMAND ${CMAKE_COMMAND} -E env python3
        "${CMAKE_CURRENT_SOURCE_DIR}/../tools/build_ca_bundle.py"
        --certs-dir "${CMAKE_CURRENT_SOURCE_DIR}/../certs"
        --output ${CA_BUNDLE}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../certs/test_ca.pem
    COMMENT "Building CA bundle"
)
add_custom_target(ca_bundle DEPENDS ${CA_BUNDLE})
add_dependencies(${COMPONENT_LIB} ca_bundle)
target_add_binary_data(${COMPONENT_LIB} "${CA_BUNDLE}" BINARY)

# -----------------------------------------------------------------------------
# Device HTTPS certificate: generated at build time and stored in NVS image
# -----------------------------------------------------------------------------
set(DEVICE_CERT "${CMAKE_BINARY_DIR}/device_cert.pem")
set(DEVICE_KEY "${CMAKE_BINARY_DIR}/device_key.pem")
add_custom_command(
    OUTPUT ${DEVICE_CERT} ${DEVICE_KEY}
    COMMAND ${CMAKE_COMMAND} -E env python3
        "${CMAKE_CURRENT_SOURCE_DIR}/../tools/generate_device_cert.py"
        --hostname auranode-default.local
        --out-cert ${DEVICE_CERT}
        --out-key ${DEVICE_KEY}
    COMMENT "Generating device certificate"
)
add_custom_target(device_cert DEPENDS ${DEVICE_CERT} ${DEVICE_KEY})

set(NVS_CONFIG_BIN "${CMAKE_BINARY_DIR}/nvs_config.bin")
add_custom_command(
    OUTPUT ${NVS_CONFIG_BIN}
    COMMAND ${CMAKE_COMMAND} -E env python3
        "${CMAKE_CURRENT_SOURCE_DIR}/../tools/build_nvs_with_cert.py"
        --cert ${DEVICE_CERT}
        --key ${DEVICE_KEY}
        --csv ${CMAKE_CURRENT_LIST_DIR}/config/nvs_config.csv
        --output ${NVS_CONFIG_BIN}
    DEPENDS ${DEVICE_CERT} ${DEVICE_KEY}
    COMMENT "Building NVS partition with device certificate"
)
add_custom_target(nvs_config_bin DEPENDS ${NVS_CONFIG_BIN})
add_dependencies(${COMPONENT_LIB} device_cert nvs_config_bin)
