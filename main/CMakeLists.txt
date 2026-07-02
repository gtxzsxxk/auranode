idf_component_register(SRCS "auranode_main.c" "scd41.c"
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_driver_i2c)
