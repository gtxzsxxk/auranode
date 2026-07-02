idf_component_register(SRCS "auranode_main.c" "scd41.c" "display.c"
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_driver_i2c nixy4__u8g2)
