#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
	char sta_ssid[33];
	char sta_ip[16];
	int8_t rssi;
	bool sta_connected;
	char ap_ssid[33];
	uint8_t ap_client_count;
	bool ap_active;
} network_state_t;

extern network_state_t g_network_state;
extern SemaphoreHandle_t g_network_state_mutex;

esp_err_t wifi_manager_init(void);
int8_t wifi_manager_get_rssi(void);
bool wifi_manager_is_sta_connected(void);
void wifi_manager_stop_ap(void);
void wifi_manager_stop_sta(void);

#endif /* WIFI_MANAGER_H */
