#include "sensor_state.h"

#include <string.h>

sensor_data_t g_sensor_data;
SemaphoreHandle_t g_sensor_data_mutex;

void sensor_state_init(void)
{
	g_sensor_data_mutex = xSemaphoreCreateMutex();
	configASSERT(g_sensor_data_mutex != NULL);
	memset(&g_sensor_data, 0, sizeof(g_sensor_data));
}
