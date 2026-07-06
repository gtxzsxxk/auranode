#include "uplink_task.h"

#include "display.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mqtt_client.h"
#include "string.h"
#include "wifi_manager.h"

#include <stdio.h>

#define TAG		   "uplink"
#define TASK_STACK_SIZE	   8192
#define TASK_PRIORITY	   3
#define CONNECT_TIMEOUT_MS 10000
#define BACKOFF_INITIAL_MS 2000
#define BACKOFF_MAX_MS	   60000

extern const uint8_t ca_bundle_pem_start[] asm("_binary_ca_bundle_pem_start");
extern const uint8_t ca_bundle_pem_end[] asm("_binary_ca_bundle_pem_end");

static auranode_config_t s_config;
static uplink_public_state_t s_public_state;
static SemaphoreHandle_t s_state_mutex;
static TaskHandle_t s_task_handle;
static volatile bool s_mqtt_connected;

static const char *state_name(uplink_state_t state)
{
	switch (state) {
	case UPLINK_STATE_OFF:
		return "Off";
	case UPLINK_STATE_DISCONNECTED:
		return "Disconnected";
	case UPLINK_STATE_CONNECTING:
		return "Connecting";
	case UPLINK_STATE_CONNECTED:
		return "Connected";
	default:
		return "Unknown";
	}
}

static void update_state(uplink_state_t state)
{
	xSemaphoreTake(s_state_mutex, portMAX_DELAY);
	s_public_state.state = state;
	xSemaphoreGive(s_state_mutex);
	ESP_LOGI(TAG, "State: %s", state_name(state));
}

static void update_last_success(void)
{
	xSemaphoreTake(s_state_mutex, portMAX_DELAY);
	s_public_state.last_success_ms =
	    (uint32_t)(esp_timer_get_time() / 1000ULL);
	xSemaphoreGive(s_state_mutex);
}

static bool sta_has_ip(void)
{
	bool connected;

	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	connected = g_network_state.sta_connected;
	xSemaphoreGive(g_network_state_mutex);
	return connected;
}

static void read_sensor(sensor_data_t *out)
{
	xSemaphoreTake(g_sensor_data_mutex, portMAX_DELAY);
	*out = g_sensor_data;
	xSemaphoreGive(g_sensor_data_mutex);
}

static bool build_payload(char *buf, size_t len)
{
	sensor_data_t data;

	read_sensor(&data);
	if (!data.ready) {
		buf[0] = '\0';
		return false;
	}

	snprintf(buf, len,
		 "{\"co2_ppm\":%u,\"temperature_c\":%.1f,\"rh_pct\":%.1f}",
		 data.co2_ppm, data.temperature_c, data.rh_pct);
	return true;
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
			       int32_t event_id, void *event_data)
{
	(void)handler_args;
	(void)base;
	(void)event_data;

	switch ((esp_mqtt_event_id_t)event_id) {
	case MQTT_EVENT_CONNECTED:
		s_mqtt_connected = true;
		if (s_task_handle != NULL)
			xTaskNotifyGive(s_task_handle);
		ESP_LOGI(TAG, "MQTT connected");
		break;
	case MQTT_EVENT_DISCONNECTED:
		s_mqtt_connected = false;
		if (s_task_handle != NULL)
			xTaskNotifyGive(s_task_handle);
		ESP_LOGI(TAG, "MQTT disconnected");
		break;
	case MQTT_EVENT_ERROR:
		ESP_LOGE(TAG, "MQTT event error");
		break;
	default:
		break;
	}
}

static esp_err_t build_mqtt_config(esp_mqtt_client_config_t *mqtt_cfg)
{
	memset(mqtt_cfg, 0, sizeof(*mqtt_cfg));

	/*
	 * The uplink device name is used only as the MQTT client identifier. AP
	 * SSID, mDNS hostname, and all other device naming use the
	 * hardware-derived AP SSID.
	 */
	if (s_config.uplink_device_name[0] != '\0')
		mqtt_cfg->credentials.client_id = s_config.uplink_device_name;

	if (s_config.mqtt_host[0] == '\0')
		return ESP_ERR_INVALID_STATE;

	mqtt_cfg->broker.address.hostname = s_config.mqtt_host;
	mqtt_cfg->broker.address.port = s_config.mqtt_port;
	mqtt_cfg->credentials.username =
	    s_config.mqtt_user[0] != '\0' ? s_config.mqtt_user : NULL;
	mqtt_cfg->credentials.authentication.password =
	    s_config.mqtt_pass[0] != '\0' ? s_config.mqtt_pass : NULL;

	if (s_config.mqtt_port == 8883) {
		mqtt_cfg->broker.address.transport = MQTT_TRANSPORT_OVER_SSL;
		mqtt_cfg->broker.verification.certificate =
		    (const char *)ca_bundle_pem_start;
		mqtt_cfg->broker.verification.certificate_len =
		    ca_bundle_pem_end - ca_bundle_pem_start;
	} else {
		mqtt_cfg->broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
	}

	return ESP_OK;
}

static uint32_t next_backoff(uint32_t current)
{
	uint32_t next = current * 2;

	if (next > BACKOFF_MAX_MS || next < current)
		next = BACKOFF_MAX_MS;
	return next;
}

static void mqtt_publish_loop(uint32_t *backoff_ms)
{
	char payload[128];
	const char *topic = s_config.mqtt_topic;

	if (topic == NULL || topic[0] == '\0') {
		ESP_LOGW(TAG, "No MQTT topic configured");
		update_state(UPLINK_STATE_DISCONNECTED);
		vTaskDelay(pdMS_TO_TICKS(*backoff_ms));
		*backoff_ms = next_backoff(*backoff_ms);
		return;
	}

	esp_mqtt_client_config_t mqtt_cfg;
	esp_err_t err = build_mqtt_config(&mqtt_cfg);
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "Invalid MQTT config, retry in %u ms",
			 *backoff_ms);
		update_state(UPLINK_STATE_DISCONNECTED);
		vTaskDelay(pdMS_TO_TICKS(*backoff_ms));
		*backoff_ms = next_backoff(*backoff_ms);
		return;
	}

	update_state(UPLINK_STATE_CONNECTING);
	s_mqtt_connected = false;

	esp_mqtt_client_handle_t client = esp_mqtt_client_init(&mqtt_cfg);
	if (client == NULL) {
		ESP_LOGE(TAG, "MQTT client init failed");
		update_state(UPLINK_STATE_DISCONNECTED);
		vTaskDelay(pdMS_TO_TICKS(*backoff_ms));
		*backoff_ms = next_backoff(*backoff_ms);
		return;
	}

	ESP_ERROR_CHECK(esp_mqtt_client_register_event(
	    client, ESP_EVENT_ANY_ID, &mqtt_event_handler, NULL));
	ESP_ERROR_CHECK(esp_mqtt_client_start(client));

	ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(CONNECT_TIMEOUT_MS));

	if (!s_mqtt_connected) {
		ESP_LOGW(TAG, "Connection timeout");
		esp_mqtt_client_destroy(client);
		update_state(UPLINK_STATE_DISCONNECTED);
		vTaskDelay(pdMS_TO_TICKS(*backoff_ms));
		*backoff_ms = next_backoff(*backoff_ms);
		return;
	}

	update_state(UPLINK_STATE_CONNECTED);
	*backoff_ms = BACKOFF_INITIAL_MS;

	while (s_mqtt_connected && sta_has_ip()) {
		if (build_payload(payload, sizeof(payload))) {
			int msg_id = esp_mqtt_client_publish(client, topic,
							     payload, 0, 0, 0);
			if (msg_id < 0) {
				ESP_LOGE(TAG, "Publish failed, id=%d", msg_id);
			} else {
				update_last_success();
				ESP_LOGI(TAG, "Published telemetry, id=%d",
					 msg_id);
			}
		}
		vTaskDelay(pdMS_TO_TICKS(s_config.uplink_interval_s * 1000));
	}

	esp_mqtt_client_destroy(client);
	update_state(UPLINK_STATE_DISCONNECTED);
	ESP_LOGW(TAG, "Connection lost, reconnect in %u ms", *backoff_ms);
	vTaskDelay(pdMS_TO_TICKS(*backoff_ms));
	*backoff_ms = next_backoff(*backoff_ms);
}

static void http_publish_loop(uint32_t *backoff_ms)
{
	char payload[128];

	if (s_config.http_url[0] == '\0') {
		ESP_LOGW(TAG, "HTTP URL not configured, retry in %u ms",
			 *backoff_ms);
		update_state(UPLINK_STATE_DISCONNECTED);
		vTaskDelay(pdMS_TO_TICKS(*backoff_ms));
		*backoff_ms = next_backoff(*backoff_ms);
		return;
	}

	update_state(UPLINK_STATE_CONNECTED);

	while (sta_has_ip()) {
		if (!build_payload(payload, sizeof(payload))) {
			vTaskDelay(
			    pdMS_TO_TICKS(s_config.uplink_interval_s * 1000));
			continue;
		}

		esp_http_client_config_t cfg = {
		    .url = s_config.http_url,
		    .method = HTTP_METHOD_POST,
		    .cert_pem = s_config.http_insecure
				    ? NULL
				    : (const char *)ca_bundle_pem_start,
		    .cert_len = s_config.http_insecure
				    ? 0
				    : (ca_bundle_pem_end - ca_bundle_pem_start),
		    .skip_cert_common_name_check = s_config.http_insecure,
		    .timeout_ms = 10000,
		};

		esp_http_client_handle_t client = esp_http_client_init(&cfg);
		if (client == NULL) {
			ESP_LOGE(TAG, "HTTP client init failed");
			update_state(UPLINK_STATE_DISCONNECTED);
			vTaskDelay(pdMS_TO_TICKS(*backoff_ms));
			*backoff_ms = next_backoff(*backoff_ms);
			return;
		}

		esp_http_client_set_header(client, "Content-Type",
					   "application/json");
		esp_http_client_set_post_field(client, payload,
					       strlen(payload));

		esp_err_t err = esp_http_client_perform(client);
		int status = esp_http_client_get_status_code(client);

		if (err == ESP_OK && status == 200) {
			update_last_success();
			ESP_LOGI(TAG, "HTTP publish succeeded, status=%d",
				 status);
			*backoff_ms = BACKOFF_INITIAL_MS;
		} else {
			ESP_LOGW(TAG, "HTTP publish failed, err=%s status=%d",
				 esp_err_to_name(err), status);
			update_state(UPLINK_STATE_DISCONNECTED);
			vTaskDelay(pdMS_TO_TICKS(*backoff_ms));
			*backoff_ms = next_backoff(*backoff_ms);
			esp_http_client_cleanup(client);
			return;
		}

		esp_http_client_cleanup(client);
		vTaskDelay(pdMS_TO_TICKS(s_config.uplink_interval_s * 1000));
	}

	update_state(UPLINK_STATE_DISCONNECTED);
	ESP_LOGW(TAG, "STA lost IP, retry in %u ms", *backoff_ms);
	vTaskDelay(pdMS_TO_TICKS(*backoff_ms));
	*backoff_ms = next_backoff(*backoff_ms);
}

static void uplink_loop(void *pvParameters)
{
	(void)pvParameters;
	uint32_t backoff_ms = BACKOFF_INITIAL_MS;

	while (1) {
		if (strcmp(s_config.uplink_mode, "none") == 0 ||
		    s_config.uplink_interval_s == 0) {
			update_state(UPLINK_STATE_OFF);
			vTaskDelay(pdMS_TO_TICKS(5000));
			continue;
		}

		if (!sta_has_ip()) {
			update_state(UPLINK_STATE_DISCONNECTED);
			vTaskDelay(pdMS_TO_TICKS(2000));
			continue;
		}

		if (strcmp(s_config.uplink_mode, "mqtt") == 0) {
			mqtt_publish_loop(&backoff_ms);
		} else if (strcmp(s_config.uplink_mode, "http") == 0) {
			http_publish_loop(&backoff_ms);
		} else {
			ESP_LOGW(TAG,
				 "Unknown uplink mode '%s', treating as off",
				 s_config.uplink_mode);
			update_state(UPLINK_STATE_OFF);
			vTaskDelay(pdMS_TO_TICKS(5000));
		}
	}
}

void uplink_task_start(const auranode_config_t *cfg)
{
	if (cfg == NULL)
		return;

	s_config = *cfg;
	s_public_state = (uplink_public_state_t){
	    .state = strcmp(s_config.uplink_mode, "none") == 0
			 ? UPLINK_STATE_OFF
			 : UPLINK_STATE_DISCONNECTED,
	    .last_success_ms = 0,
	    .interval_s = s_config.uplink_interval_s,
	};
	strlcpy(s_public_state.mode, s_config.uplink_mode,
		sizeof(s_public_state.mode));

	s_state_mutex = xSemaphoreCreateMutex();
	configASSERT(s_state_mutex != NULL);

	BaseType_t created = xTaskCreate(uplink_loop, "uplink", TASK_STACK_SIZE,
					 NULL, TASK_PRIORITY, &s_task_handle);
	(void)created;
	configASSERT(created == pdPASS);
}

uplink_public_state_t uplink_get_state(void)
{
	uplink_public_state_t state;

	xSemaphoreTake(s_state_mutex, portMAX_DELAY);
	state = s_public_state;
	xSemaphoreGive(s_state_mutex);
	return state;
}
