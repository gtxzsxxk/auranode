#include "wifi_manager.h"

#include "config/generated_config.h"
#include "config_manager.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "lifecycle.h"
#include "lwip/ip4_addr.h"
#include "mdns_manager.h"
#include "nvs_config.h"
#include "string.h"
#include "system_commands.h"

#define TAG "wifi_manager"

static esp_netif_t *s_ap_netif;
static esp_netif_t *s_sta_netif;
static esp_timer_handle_t s_ap_stop_timer;
static bool s_sta_configured;

static void ap_stop_timer_callback(void *arg);

network_state_t g_network_state;
SemaphoreHandle_t g_network_state_mutex;

/*
 * Build the hardware-derived AP SSID. This is the canonical device name
 * used for AP broadcast, mDNS hostname, and the setup page. It must not
 * be confused with the user-configurable device_name field, which is
 * reserved for the MQTT client ID.
 */
static void build_ap_ssid(char *out, size_t len)
{
	nvs_config_build_device_name(out, len);
}

static void update_ap_client_count(int delta)
{
	uint8_t old;
	uint8_t count;

	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	old = g_network_state.ap_client_count;
	if (delta > 0) {
		g_network_state.ap_client_count++;
	} else if (g_network_state.ap_client_count > 0) {
		g_network_state.ap_client_count--;
	}
	count = g_network_state.ap_client_count;
	xSemaphoreGive(g_network_state_mutex);

	lifecycle_set_ap_client_count(count);
	ESP_LOGW(TAG, "AP clients %u -> %u", old, count);
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
			       int32_t event_id, void *event_data)
{
	(void)arg;
	(void)event_data;

	if (event_base == WIFI_EVENT) {
		switch (event_id) {
		case WIFI_EVENT_AP_STACONNECTED:
			update_ap_client_count(1);
			break;
		case WIFI_EVENT_AP_STADISCONNECTED:
			update_ap_client_count(-1);
			break;
		case WIFI_EVENT_STA_DISCONNECTED: {
			wifi_event_sta_disconnected_t *event =
			    (wifi_event_sta_disconnected_t *)event_data;
			wifi_mode_t mode;
			esp_err_t mode_err = esp_wifi_get_mode(&mode);

			xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
			g_network_state.sta_connected = false;
			g_network_state.sta_ip[0] = '\0';
			g_network_state.rssi = 0;
			xSemaphoreGive(g_network_state_mutex);

			ESP_LOGW(TAG, "STA disconnected, reason=%u ssid=%.*s",
				 event->reason, event->ssid_len, event->ssid);

			/* Reconnect unless we intentionally switched to AP-only
			 * mode.
			 */
			if (mode_err == ESP_OK &&
			    (mode == WIFI_MODE_STA ||
			     mode == WIFI_MODE_APSTA) &&
			    s_sta_configured) {
				ESP_LOGW(TAG, "Reconnecting to STA");
				esp_err_t conn_err = esp_wifi_connect();
				if (conn_err != ESP_OK) {
					ESP_LOGE(TAG, "Reconnect failed: %s",
						 esp_err_to_name(conn_err));
				}
			}
			break;
		}
		default:
			break;
		}
	} else if (event_base == IP_EVENT) {
		switch (event_id) {
		case IP_EVENT_ASSIGNED_IP_TO_CLIENT: {
			xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
			(void)mdns_manager_start(g_network_state.ap_ssid);
			if (!g_network_state.sta_connected) {
				snprintf(g_network_state.sta_ip,
					 sizeof(g_network_state.sta_ip),
					 "192.168.4.1");
			}
			xSemaphoreGive(g_network_state_mutex);
			break;
		}
		case IP_EVENT_STA_GOT_IP: {
			ip_event_got_ip_t *event =
			    (ip_event_got_ip_t *)event_data;

			xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
			snprintf(g_network_state.sta_ip,
				 sizeof(g_network_state.sta_ip), IPSTR,
				 IP2STR(&event->ip_info.ip));
			g_network_state.sta_connected = true;
			(void)mdns_manager_start(g_network_state.ap_ssid);
			xSemaphoreGive(g_network_state_mutex);
			ESP_LOGW(TAG, "STA got IP: %s", g_network_state.sta_ip);

			/* Successful STA connection: close provisioning AP
			 * after leaving the Wi-Fi event context.
			 */
			ESP_ERROR_CHECK(
			    esp_timer_start_once(s_ap_stop_timer, 1));
			break;
		}
		case IP_EVENT_STA_LOST_IP:
			xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
			g_network_state.sta_connected = false;
			g_network_state.sta_ip[0] = '\0';
			g_network_state.rssi = 0;
			xSemaphoreGive(g_network_state_mutex);
			ESP_LOGW(TAG, "STA lost IP");
			break;
		default:
			break;
		}
	}
}

esp_err_t wifi_manager_init(void)
{
	g_network_state_mutex = xSemaphoreCreateMutex();
	if (g_network_state_mutex == NULL) {
		ESP_LOGE(TAG, "Failed to create network state mutex");
		return ESP_ERR_NO_MEM;
	}

	memset(&g_network_state, 0, sizeof(g_network_state));

	ESP_ERROR_CHECK(esp_netif_init());
	ESP_ERROR_CHECK(esp_event_loop_create_default());

	ESP_ERROR_CHECK(esp_event_handler_instance_register(
	    WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
	ESP_ERROR_CHECK(esp_event_handler_instance_register(
	    IP_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));

	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&cfg));

	build_ap_ssid(g_network_state.ap_ssid, sizeof(g_network_state.ap_ssid));

	wifi_config_t ap_config = {
	    .ap =
		{
		    .ssid_len = (uint8_t)strlen(g_network_state.ap_ssid),
		    .channel = 6,
		    .max_connection = 4,
		    .authmode = WIFI_AUTH_WPA2_PSK,
		    .pmf_cfg = {.required = false},
		},
	};
	strlcpy((char *)ap_config.ap.ssid, g_network_state.ap_ssid,
		sizeof(ap_config.ap.ssid));

	const char *password = config_manager_get_ap_password();
	if (password[0] == '\0') {
		ESP_LOGE(TAG, "AP password not set, refusing to start AP");
		return ESP_FAIL;
	}
	strlcpy((char *)ap_config.ap.password, password,
		sizeof(ap_config.ap.password));

	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));

	wifi_country_t country = {
	    .cc = "CN",
	    .schan = 1,
	    .nchan = 13,
	    .max_tx_power = 20,
	    .policy = WIFI_COUNTRY_POLICY_MANUAL,
	};
	ESP_ERROR_CHECK(esp_wifi_set_country(&country));

	s_ap_netif = esp_netif_create_default_wifi_ap();
	s_sta_netif = esp_netif_create_default_wifi_sta();

	ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_config));
	ESP_ERROR_CHECK(esp_wifi_start());

	/* Boost AP TX power: 52 x 0.25 dBm = 13 dBm. This makes the SSID
	 * visible on phones that otherwise cannot detect the C3 SuperMini AP.
	 */
	ESP_ERROR_CHECK(esp_wifi_set_max_tx_power(52));

	const esp_timer_create_args_t ap_stop_timer_args = {
	    .callback = &ap_stop_timer_callback,
	    .name = "ap_stop",
	};
	ESP_ERROR_CHECK(
	    esp_timer_create(&ap_stop_timer_args, &s_ap_stop_timer));

	{
		auranode_config_t cfg;

		if (nvs_config_load(&cfg) == ESP_OK &&
		    cfg.wifi_ssid[0] != '\0') {
			wifi_config_t sta_config = {0};

			s_sta_configured = true;

			strlcpy((char *)sta_config.sta.ssid, cfg.wifi_ssid,
				sizeof(sta_config.sta.ssid));
			strlcpy((char *)sta_config.sta.password, cfg.wifi_pass,
				sizeof(sta_config.sta.password));
			ESP_ERROR_CHECK(
			    esp_wifi_set_config(WIFI_IF_STA, &sta_config));

			xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
			strlcpy(g_network_state.sta_ssid, cfg.wifi_ssid,
				sizeof(g_network_state.sta_ssid));
			xSemaphoreGive(g_network_state_mutex);

			ESP_LOGW(TAG, "Connecting to saved STA SSID: %s",
				 cfg.wifi_ssid);
			esp_err_t conn_err = esp_wifi_connect();
			if (conn_err != ESP_OK) {
				ESP_LOGE(TAG, "esp_wifi_connect failed: %s",
					 esp_err_to_name(conn_err));
			}
		}
	}

	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	g_network_state.ap_active = true;
	xSemaphoreGive(g_network_state_mutex);

	ESP_LOGW(TAG, "WiFi APSTA started, SSID=%s", g_network_state.ap_ssid);
	return ESP_OK;
}

int8_t wifi_manager_get_rssi(void)
{
	int rssi = 0;

	if (esp_wifi_sta_get_rssi(&rssi) != ESP_OK)
		rssi = 0;
	return (int8_t)rssi;
}

static void ap_stop_timer_callback(void *arg)
{
	(void)arg;
	if (!system_commands_wifi_stop_ap()) {
		ESP_LOGE(TAG,
			 "Failed to queue AP stop from ap_stop_timer callback");
	}
}

bool wifi_manager_is_sta_connected(void)
{
	bool connected;

	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	connected = g_network_state.sta_connected;
	xSemaphoreGive(g_network_state_mutex);
	return connected;
}

static void clear_ap_state(void)
{
	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	g_network_state.ap_active = false;
	g_network_state.ap_client_count = 0;
	xSemaphoreGive(g_network_state_mutex);
}

static void clear_sta_state(void)
{
	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	g_network_state.sta_connected = false;
	g_network_state.sta_ip[0] = '\0';
	g_network_state.rssi = 0;
	xSemaphoreGive(g_network_state_mutex);
}

void wifi_manager_stop_ap(void)
{
	bool had_ap;

	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	had_ap = g_network_state.ap_active;
	xSemaphoreGive(g_network_state_mutex);

	if (!had_ap)
		return;

	ESP_LOGW(TAG, "Stopping AP and switching to STA mode");

	wifi_mode_t mode;
	if (esp_wifi_get_mode(&mode) != ESP_OK)
		mode = WIFI_MODE_APSTA;

	esp_err_t err;

	if (mode == WIFI_MODE_AP) {
		err = esp_wifi_stop();
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "Failed to stop AP: %s",
				 esp_err_to_name(err));
			return;
		}
		clear_ap_state();
	} else if (mode == WIFI_MODE_APSTA) {
		err = esp_wifi_stop();
		if (err != ESP_OK) {
			ESP_LOGE(TAG,
				 "Failed to stop APSTA before STA switch: %s",
				 esp_err_to_name(err));
			return;
		}
		clear_ap_state();

		err = esp_wifi_set_mode(WIFI_MODE_STA);
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "Failed to set STA mode: %s",
				 esp_err_to_name(err));
			return;
		}
		err = esp_wifi_start();
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "Failed to start STA mode: %s",
				 esp_err_to_name(err));
			return;
		}

		clear_sta_state();

		if (s_sta_configured) {
			err = esp_wifi_connect();
			if (err != ESP_OK) {
				ESP_LOGW(TAG, "STA connect failed: %s",
					 esp_err_to_name(err));
			} else {
				ESP_LOGI(TAG, "STA reconnect started");
			}
		}
	}
}

void wifi_manager_stop_sta(void)
{
	bool had_sta;

	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	had_sta = g_network_state.sta_connected ||
		  g_network_state.sta_ssid[0] != '\0';
	xSemaphoreGive(g_network_state_mutex);

	if (!had_sta)
		return;

	ESP_LOGW(TAG, "Stopping STA and switching to AP mode");

	wifi_mode_t mode;
	if (esp_wifi_get_mode(&mode) != ESP_OK)
		mode = WIFI_MODE_APSTA;

	esp_err_t err;

	if (mode == WIFI_MODE_STA) {
		err = esp_wifi_stop();
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "Failed to stop STA: %s",
				 esp_err_to_name(err));
			return;
		}
		clear_sta_state();
	} else if (mode == WIFI_MODE_APSTA) {
		err = esp_wifi_stop();
		if (err != ESP_OK) {
			ESP_LOGE(TAG,
				 "Failed to stop APSTA before AP switch: %s",
				 esp_err_to_name(err));
			return;
		}
		clear_sta_state();

		err = esp_wifi_set_mode(WIFI_MODE_AP);
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "Failed to set AP mode: %s",
				 esp_err_to_name(err));
			return;
		}
		err = esp_wifi_start();
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "Failed to start AP mode: %s",
				 esp_err_to_name(err));
			return;
		}

		clear_ap_state();

		xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
		g_network_state.ap_active = true;
		xSemaphoreGive(g_network_state_mutex);
	}
}
