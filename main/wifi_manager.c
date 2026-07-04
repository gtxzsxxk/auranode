#include "wifi_manager.h"

#include "string.h"

network_state_t g_network_state;
SemaphoreHandle_t g_network_state_mutex;

esp_err_t wifi_manager_init(void)
{
	g_network_state_mutex = xSemaphoreCreateMutex();
	configASSERT(g_network_state_mutex != NULL);

	memset(&g_network_state, 0, sizeof(g_network_state));
	return ESP_OK;
}

int8_t wifi_manager_get_rssi(void)
{
	return 0;
}
