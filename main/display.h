#ifndef DISPLAY_H
#define DISPLAY_H

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DISPLAY_TASK_STACK_SIZE 8192
#define DISPLAY_TASK_PRIORITY	4

#define OLED_I2C_ADDR 0x3C

/**
 * @brief Comfort/air-quality levels.
 */
typedef enum {
	AIR_EXCELLENT,
	AIR_GOOD,
	AIR_FAIR,
	AIR_POOR,
} air_quality_t;

/**
 * @brief Sensor data shared between SCD41 reader and display tasks.
 */
typedef struct {
	uint16_t co2_ppm;
	float temperature_c;
	float rh_pct;
	bool ready;
	TickType_t updated_at;
} sensor_data_t;

/* Shared state. Defined in display.c. */
extern sensor_data_t g_sensor_data;
extern SemaphoreHandle_t g_sensor_data_mutex;
extern TaskHandle_t g_display_task_handle;

/**
 * @brief Initialize u8g2 and the SH1106 OLED.
 *
 * Adds the OLED device to the existing I²C master bus.
 *
 * @param bus_handle Existing I²C master bus handle.
 * @return ESP_OK on success, or an error from i2c_master_bus_add_device / u8g2.
 */
esp_err_t display_init(i2c_master_bus_handle_t bus_handle);

/**
 * @brief FreeRTOS task entry point for the display renderer.
 *
 * @param pvParameters Unused (cast to NULL).
 */
void display_task(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* DISPLAY_H */
