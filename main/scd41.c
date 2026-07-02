#include "scd41.h"
#include "esp_log.h"

#define TAG "scd41"

#define SCD41_CMD_START_PERIODIC_MEASUREMENT 0x21B1
#define SCD41_CMD_READ_MEASUREMENT           0xEC05
#define SCD41_CMD_STOP_PERIODIC_MEASUREMENT  0x3F86
#define SCD41_CMD_GET_DATA_READY_STATUS      0xE4B8

static uint8_t scd41_crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            if (crc & 0x80) {
                crc = (crc << 1) ^ 0x31;
            } else {
                crc = crc << 1;
            }
        }
    }
    return crc;
}

static esp_err_t scd41_send_command(i2c_master_dev_handle_t dev, uint16_t cmd)
{
    uint8_t buf[2] = { (uint8_t)(cmd >> 8), (uint8_t)(cmd & 0xFF) };
    return i2c_master_transmit(dev, buf, sizeof(buf), 100);
}

static esp_err_t scd41_read_words(i2c_master_dev_handle_t dev, uint16_t cmd,
                                   uint8_t *data, size_t len)
{
    uint8_t cmd_buf[2] = { (uint8_t)(cmd >> 8), (uint8_t)(cmd & 0xFF) };
    return i2c_master_transmit_receive(dev, cmd_buf, sizeof(cmd_buf), data, len, 100);
}

esp_err_t scd41_init(i2c_master_bus_handle_t bus_handle, i2c_master_dev_handle_t *out_dev)
{
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = SCD41_I2C_ADDR,
        .scl_speed_hz = 100000,
        .scl_wait_us = 0,
    };
    return i2c_master_bus_add_device(bus_handle, &dev_cfg, out_dev);
}

esp_err_t scd41_start_periodic_measurement(i2c_master_dev_handle_t dev)
{
    return scd41_send_command(dev, SCD41_CMD_START_PERIODIC_MEASUREMENT);
}

esp_err_t scd41_stop_periodic_measurement(i2c_master_dev_handle_t dev)
{
    return scd41_send_command(dev, SCD41_CMD_STOP_PERIODIC_MEASUREMENT);
}

esp_err_t scd41_get_data_ready_status(i2c_master_dev_handle_t dev, bool *ready)
{
    uint8_t data[3];
    esp_err_t err = scd41_read_words(dev, SCD41_CMD_GET_DATA_READY_STATUS, data, sizeof(data));
    if (err != ESP_OK) {
        return err;
    }

    if (scd41_crc8(data, 2) != data[2]) {
        ESP_LOGE(TAG, "CRC mismatch in data ready status");
        return ESP_ERR_INVALID_CRC;
    }

    uint16_t status = (uint16_t)((data[0] << 8) | data[1]);
    *ready = (status & 0x07FF) != 0;
    return ESP_OK;
}

esp_err_t scd41_read_measurement(i2c_master_dev_handle_t dev, uint16_t *co2_ppm,
                                  float *temperature_c, float *rh_pct)
{
    uint8_t data[9];
    esp_err_t err = scd41_read_words(dev, SCD41_CMD_READ_MEASUREMENT, data, sizeof(data));
    if (err != ESP_OK) {
        return err;
    }

    for (int i = 0; i < 3; i++) {
        const uint8_t *word = &data[i * 3];
        if (scd41_crc8(word, 2) != word[2]) {
            ESP_LOGE(TAG, "CRC mismatch in measurement word %d", i);
            return ESP_ERR_INVALID_CRC;
        }
    }

    uint16_t co2_raw = (uint16_t)((data[0] << 8) | data[1]);
    uint16_t temp_raw = (uint16_t)((data[3] << 8) | data[4]);
    uint16_t rh_raw = (uint16_t)((data[6] << 8) | data[7]);

    *co2_ppm = co2_raw;
    *temperature_c = -45.0f + 175.0f * ((float)temp_raw / 65536.0f);
    *rh_pct = 100.0f * ((float)rh_raw / 65536.0f);
    return ESP_OK;
}
