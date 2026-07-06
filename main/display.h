#ifndef DISPLAY_H
#define DISPLAY_H

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sensor_state.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DISPLAY_TASK_STACK_SIZE 8192
#define DISPLAY_TASK_PRIORITY	4

#define OLED_I2C_ADDR 0x3C

#define DISPLAY_NOTIFY_DATA  (1U << 0)
#define DISPLAY_NOTIFY_PHASE (1U << 1)

/* Shared display state. Sensor data lives in sensor_state.h. */
extern TaskHandle_t g_display_task_handle;
extern volatile bool g_sensor_fault;

esp_err_t display_init(i2c_master_bus_handle_t bus_handle);
void display_task(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* DISPLAY_H */
