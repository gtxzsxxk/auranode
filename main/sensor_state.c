#include "sensor_state.h"

#include "esp_log.h"

#include <string.h>

#define TAG "sensor_state"

sensor_data_t g_sensor_data;
SemaphoreHandle_t g_sensor_data_mutex;

esp_err_t sensor_state_init(void)
{
	g_sensor_data_mutex = xSemaphoreCreateMutex();
	if (g_sensor_data_mutex == NULL) {
		ESP_LOGE(TAG, "Failed to create sensor data mutex");
		return ESP_ERR_NO_MEM;
	}
	memset(&g_sensor_data, 0, sizeof(g_sensor_data));
	return ESP_OK;
}
