#ifndef SENSOR_STATE_H
#define SENSOR_STATE_H

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
	uint16_t co2_ppm;
	float temperature_c;
	float rh_pct;
	bool ready;
} sensor_data_t;

extern sensor_data_t g_sensor_data;
extern SemaphoreHandle_t g_sensor_data_mutex;

esp_err_t sensor_state_init(void);
void sensor_state_set_fault(bool fault);
bool sensor_state_is_fault(void);

#endif /* SENSOR_STATE_H */
