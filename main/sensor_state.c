#include "sensor_state.h"

#include "esp_log.h"

#include <string.h>

#define TAG "sensor_state"

sensor_data_t g_sensor_data;
SemaphoreHandle_t g_sensor_data_mutex;
static volatile bool s_sensor_fault;
static SemaphoreHandle_t s_fault_mutex;

esp_err_t sensor_state_init(void)
{
	g_sensor_data_mutex = xSemaphoreCreateMutex();
	if (g_sensor_data_mutex == NULL) {
		ESP_LOGE(TAG, "Failed to create sensor data mutex");
		return ESP_ERR_NO_MEM;
	}

	s_fault_mutex = xSemaphoreCreateMutex();
	if (s_fault_mutex == NULL) {
		ESP_LOGE(TAG, "Failed to create sensor fault mutex");
		vSemaphoreDelete(g_sensor_data_mutex);
		g_sensor_data_mutex = NULL;
		return ESP_ERR_NO_MEM;
	}

	memset(&g_sensor_data, 0, sizeof(g_sensor_data));
	s_sensor_fault = false;
	return ESP_OK;
}

void sensor_state_set_fault(bool fault)
{
	xSemaphoreTake(s_fault_mutex, portMAX_DELAY);
	s_sensor_fault = fault;
	xSemaphoreGive(s_fault_mutex);
}

bool sensor_state_is_fault(void)
{
	bool fault;

	xSemaphoreTake(s_fault_mutex, portMAX_DELAY);
	fault = s_sensor_fault;
	xSemaphoreGive(s_fault_mutex);
	return fault;
}
