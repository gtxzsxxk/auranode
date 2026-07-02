#ifndef SCD41_H
#define SCD41_H

#include "driver/i2c_master.h"
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#define SCD41_I2C_ADDR 0x62

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t scd41_init(i2c_master_bus_handle_t bus_handle, i2c_master_dev_handle_t *out_dev);
esp_err_t scd41_start_periodic_measurement(i2c_master_dev_handle_t dev);
esp_err_t scd41_stop_periodic_measurement(i2c_master_dev_handle_t dev);
esp_err_t scd41_get_data_ready_status(i2c_master_dev_handle_t dev, bool *ready);
esp_err_t scd41_read_measurement(i2c_master_dev_handle_t dev, uint16_t *co2_ppm,
                                  float *temperature_c, float *rh_pct);

#ifdef __cplusplus
}
#endif

#endif /* SCD41_H */
