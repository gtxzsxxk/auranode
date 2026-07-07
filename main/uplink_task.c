#include "uplink_task.h"

#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_tls_errors.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mqtt_client.h"
#include "sensor_state.h"
#include "string.h"
#include "time_utils.h"
#include "wifi_manager.h"

#include <stdio.h>

#define TAG			 "uplink"
#define TASK_STACK_SIZE		 8192
#define TASK_PRIORITY		 3
#define CONNECT_TIMEOUT_MS	 10000
#define BACKOFF_INITIAL_MS	 2000
#define BACKOFF_MAX_MS		 60000
#define CLIENT_ERROR_INTERVAL_MS 60000

extern const uint8_t ca_bundle_pem_start[] asm("_binary_ca_bundle_pem_start");
extern const uint8_t ca_bundle_pem_end[] asm("_binary_ca_bundle_pem_end");

static auranode_config_t s_config;
static uplink_public_state_t s_public_state;
static SemaphoreHandle_t s_state_mutex;
static TaskHandle_t s_task_handle;
static volatile bool s_mqtt_connected;
static char s_ca_bundle_pem[4096];

const char *uplink_state_name(uplink_state_t state)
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

static void update_state_ex(uplink_state_t state,
			    uplink_error_category_t category, int status_code,
			    const char *text)
{
	xSemaphoreTake(s_state_mutex, portMAX_DELAY);
	s_public_state.state = state;
	s_public_state.last_error_category = category;
	s_public_state.last_status_code = status_code;
	if (text != NULL) {
		strlcpy(s_public_state.last_error_text, text,
			sizeof(s_public_state.last_error_text));
	} else {
		s_public_state.last_error_text[0] = '\0';
	}
	xSemaphoreGive(s_state_mutex);
	ESP_LOGW(TAG, "State: %s", uplink_state_name(state));
}

static void update_state(uplink_state_t state)
{
	update_state_ex(state, UPLINK_ERR_NONE, 0, "");
}

static void update_last_success(void)
{
	xSemaphoreTake(s_state_mutex, portMAX_DELAY);
	s_public_state.last_success_ms = time_ms();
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
		ESP_LOGW(TAG, "MQTT connected");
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

static bool mqtt_needs_tls(const auranode_config_t *cfg)
{
	return cfg->mqtt_port == 8883 || cfg->mqtt_port == 443;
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

	if (mqtt_needs_tls(&s_config)) {
		mqtt_cfg->broker.address.transport = MQTT_TRANSPORT_OVER_SSL;
		/* ESP-IDF treats non-zero certificate_len as DER; pass a
		 * null-terminated PEM buffer with len==0 so it is parsed as
		 * PEM.
		 */
		mqtt_cfg->broker.verification.certificate = s_ca_bundle_pem;
		mqtt_cfg->broker.verification.certificate_len = 0;
	} else {
		mqtt_cfg->broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
	}

	return ESP_OK;
}

static bool load_ca_bundle(void)
{
	size_t len = (size_t)(ca_bundle_pem_end - ca_bundle_pem_start);

	if (len == 0 || len >= sizeof(s_ca_bundle_pem)) {
		ESP_LOGE(TAG, "CA bundle too large or empty (%zu bytes)", len);
		return false;
	}

	memcpy(s_ca_bundle_pem, ca_bundle_pem_start, len);
	s_ca_bundle_pem[len] = '\0';
	ESP_LOGW(TAG, "CA bundle loaded, %zu bytes", len);
	return true;
}

static uint32_t next_backoff(uint32_t current)
{
	uint32_t next = current * 2;

	if (next > BACKOFF_MAX_MS || next < current)
		next = BACKOFF_MAX_MS;
	return next;
}

static bool category_uses_backoff(uplink_error_category_t category)
{
	switch (category) {
	case UPLINK_ERR_CLIENT:
	case UPLINK_ERR_TLS_CERT:
		return false;
	default:
		return true;
	}
}

static void categorize_http_failure(esp_http_client_handle_t client,
				    esp_err_t err, int status_code,
				    uplink_error_category_t *category,
				    int *out_status, char *text,
				    size_t text_size)
{
	*out_status = status_code;

	if (err == ESP_OK && status_code >= 200 && status_code < 300) {
		*category = UPLINK_ERR_NONE;
		if (status_code == 200)
			strlcpy(text, "200 OK", text_size);
		else
			snprintf(text, text_size, "%d OK", status_code);
		return;
	}

	if (status_code >= 300 && status_code < 400) {
		*category = UPLINK_ERR_CLIENT;
		strlcpy(text, "3xx Redirect", text_size);
		return;
	}

	if (status_code >= 400 && status_code < 500) {
		*category = UPLINK_ERR_CLIENT;
		switch (status_code) {
		case 400:
			strlcpy(text, "400 Bad Request", text_size);
			break;
		case 401:
			strlcpy(text, "401 Unauthorized", text_size);
			break;
		case 403:
			strlcpy(text, "403 Forbidden", text_size);
			break;
		case 404:
			strlcpy(text, "404 Not Found", text_size);
			break;
		case 405:
			strlcpy(text, "405 Not Allowed", text_size);
			break;
		case 429:
			strlcpy(text, "429 Too Many", text_size);
			break;
		default:
			strlcpy(text, "4xx Client", text_size);
			break;
		}
		return;
	}

	if (status_code >= 500 && status_code < 600) {
		*category = UPLINK_ERR_SERVER;
		switch (status_code) {
		case 500:
			strlcpy(text, "500 Server", text_size);
			break;
		case 502:
			strlcpy(text, "502 Bad Gateway", text_size);
			break;
		case 503:
			strlcpy(text, "503 Unavailable", text_size);
			break;
		case 504:
			strlcpy(text, "504 Gateway T/O", text_size);
			break;
		default:
			strlcpy(text, "5xx Server", text_size);
			break;
		}
		return;
	}

	switch (err) {
	case ESP_ERR_HTTP_CONNECT: {
		int tls_code = 0;
		int tls_flags = 0;

		(void)esp_http_client_get_and_clear_last_tls_error(
		    client, &tls_code, &tls_flags);

		if (tls_code == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME) {
			*category = UPLINK_ERR_DNS;
			strlcpy(text, "DNS fail", text_size);
		} else if (tls_flags != 0) {
			*category = UPLINK_ERR_TLS_CERT;
			strlcpy(text, "TLS cert", text_size);
		} else if (tls_code == ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT) {
			*category = UPLINK_ERR_TIMEOUT;
			strlcpy(text, "TLS timeout", text_size);
		} else if (tls_code ==
			   ESP_ERR_ESP_TLS_SERVER_HANDSHAKE_TIMEOUT) {
			*category = UPLINK_ERR_TIMEOUT;
			strlcpy(text, "TLS timeout", text_size);
		} else if (tls_code != 0) {
			*category = UPLINK_ERR_TLS;
			strlcpy(text, "TLS fail", text_size);
		} else {
			*category = UPLINK_ERR_TRANSPORT;
			strlcpy(text, "Connect fail", text_size);
		}
		break;
	}
	case ESP_ERR_HTTP_WRITE_DATA:
		*category = UPLINK_ERR_TRANSPORT;
		strlcpy(text, "Send fail", text_size);
		break;
	case ESP_ERR_HTTP_FETCH_HEADER:
		*category = UPLINK_ERR_TRANSPORT;
		strlcpy(text, "Read fail", text_size);
		break;
	case ESP_ERR_HTTP_READ_TIMEOUT:
	case ESP_ERR_HTTP_EAGAIN:
		*category = UPLINK_ERR_TIMEOUT;
		strlcpy(text, "Timeout", text_size);
		break;
	case ESP_ERR_HTTP_CONNECTION_CLOSED:
		*category = UPLINK_ERR_TRANSPORT;
		strlcpy(text, "Conn reset", text_size);
		break;
	case ESP_ERR_HTTP_INCOMPLETE_DATA:
		*category = UPLINK_ERR_TRANSPORT;
		strlcpy(text, "Incomplete", text_size);
		break;
	case ESP_ERR_HTTP_INVALID_TRANSPORT:
	case ESP_ERR_INVALID_ARG:
		*category = UPLINK_ERR_CLIENT;
		strlcpy(text, "Bad URL", text_size);
		break;
	case ESP_ERR_HTTP_MAX_REDIRECT:
		*category = UPLINK_ERR_CLIENT;
		strlcpy(text, "Redirect", text_size);
		break;
	default:
		*category = UPLINK_ERR_UNKNOWN;
		strlcpy(text, "Upload fail", text_size);
		break;
	}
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

	esp_err_t reg_err = esp_mqtt_client_register_event(
	    client, ESP_EVENT_ANY_ID, &mqtt_event_handler, NULL);
	if (reg_err != ESP_OK) {
		ESP_LOGE(TAG, "MQTT register event failed: %s",
			 esp_err_to_name(reg_err));
		esp_mqtt_client_destroy(client);
		update_state(UPLINK_STATE_DISCONNECTED);
		vTaskDelay(pdMS_TO_TICKS(*backoff_ms));
		*backoff_ms = next_backoff(*backoff_ms);
		return;
	}

	esp_err_t start_err = esp_mqtt_client_start(client);
	if (start_err != ESP_OK) {
		ESP_LOGE(TAG, "MQTT client start failed: %s",
			 esp_err_to_name(start_err));
		esp_mqtt_client_destroy(client);
		update_state(UPLINK_STATE_DISCONNECTED);
		vTaskDelay(pdMS_TO_TICKS(*backoff_ms));
		*backoff_ms = next_backoff(*backoff_ms);
		return;
	}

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
				ESP_LOGW(TAG, "Published telemetry, id=%d",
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
			 CLIENT_ERROR_INTERVAL_MS);
		update_state_ex(UPLINK_STATE_DISCONNECTED, UPLINK_ERR_CLIENT, 0,
				"Bad URL");
		vTaskDelay(pdMS_TO_TICKS(CLIENT_ERROR_INTERVAL_MS));
		return;
	}

	ESP_LOGW(TAG, "HTTP publish start: url=%s insecure=%s",
		 s_config.http_url, s_config.http_insecure ? "yes" : "no");

	update_state(UPLINK_STATE_CONNECTING);

	while (sta_has_ip()) {
		if (!build_payload(payload, sizeof(payload))) {
			vTaskDelay(
			    pdMS_TO_TICKS(s_config.uplink_interval_s * 1000));
			continue;
		}

		esp_http_client_config_t cfg = {
		    .url = s_config.http_url,
		    .method = HTTP_METHOD_POST,
		    /* cert_len==0 tells esp_http_client that cert_pem is a
		     * null-terminated PEM string; non-zero lengths are treated
		     * as DER.
		     */
		    .cert_pem = s_config.http_insecure ? NULL : s_ca_bundle_pem,
		    .cert_len = 0,
		    .skip_cert_common_name_check = s_config.http_insecure,
		    .timeout_ms = 10000,
		};

		esp_http_client_handle_t client = esp_http_client_init(&cfg);
		if (client == NULL) {
			ESP_LOGE(TAG, "HTTP client init failed");
			update_state_ex(UPLINK_STATE_DISCONNECTED,
					UPLINK_ERR_CLIENT, 0, "Client init");
			vTaskDelay(pdMS_TO_TICKS(CLIENT_ERROR_INTERVAL_MS));
			return;
		}

		esp_http_client_set_header(client, "Content-Type",
					   "application/json");
		esp_http_client_set_post_field(client, payload,
					       strlen(payload));

		esp_err_t err = esp_http_client_perform(client);
		int status = esp_http_client_get_status_code(client);
		int content_len = esp_http_client_get_content_length(client);

		uplink_error_category_t category;
		int out_status;
		char error_text[UPLINK_ERROR_TEXT_LEN];

		categorize_http_failure(client, err, status, &category,
					&out_status, error_text,
					sizeof(error_text));

		if (category == UPLINK_ERR_NONE) {
			update_state_ex(UPLINK_STATE_CONNECTED, UPLINK_ERR_NONE,
					out_status, error_text);
			update_last_success();
			ESP_LOGW(TAG, "HTTP publish succeeded, status=%d",
				 out_status);
			*backoff_ms = BACKOFF_INITIAL_MS;
		} else {
			uint32_t retry_ms = category_uses_backoff(category)
						? *backoff_ms
						: CLIENT_ERROR_INTERVAL_MS;

			ESP_LOGW(TAG,
				 "HTTP publish failed, status=%d text=%s "
				 "err=%s content_len=%d url=%s",
				 out_status, error_text, esp_err_to_name(err),
				 content_len, s_config.http_url);
			update_state_ex(UPLINK_STATE_DISCONNECTED, category,
					out_status, error_text);
			vTaskDelay(pdMS_TO_TICKS(retry_ms));
			if (category_uses_backoff(category))
				*backoff_ms = next_backoff(*backoff_ms);
			else
				*backoff_ms = CLIENT_ERROR_INTERVAL_MS;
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

	ESP_LOGI(TAG, "Uplink config: mode=%s interval=%u url=%s insecure=%s",
		 s_config.uplink_mode, s_config.uplink_interval_s,
		 s_config.http_url[0] != '\0' ? s_config.http_url : "(none)",
		 s_config.http_insecure ? "yes" : "no");

	while (1) {
		if (strcmp(s_config.uplink_mode, "none") == 0 ||
		    s_config.uplink_interval_s == 0) {
			update_state(UPLINK_STATE_OFF);
			vTaskDelay(pdMS_TO_TICKS(5000));
			continue;
		}

		if (!sta_has_ip()) {
			update_state(UPLINK_STATE_DISCONNECTED);
			ESP_LOGD(TAG, "STA has no IP, waiting");
			vTaskDelay(pdMS_TO_TICKS(2000));
			continue;
		}

		ESP_LOGW(TAG, "STA has IP, starting %s publish loop",
			 s_config.uplink_mode);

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

esp_err_t uplink_task_start(const auranode_config_t *cfg)
{
	if (cfg == NULL)
		return ESP_ERR_INVALID_ARG;

	bool needs_ca_bundle = false;
	if (strcmp(cfg->uplink_mode, "mqtt") == 0 && mqtt_needs_tls(cfg))
		needs_ca_bundle = true;
	else if (strcmp(cfg->uplink_mode, "http") == 0 && !cfg->http_insecure &&
		 strncmp(cfg->http_url, "https://", 8) == 0)
		needs_ca_bundle = true;

	if (needs_ca_bundle && !load_ca_bundle()) {
		ESP_LOGE(TAG, "Failed to load CA bundle, uplink disabled");
		return ESP_OK; /* boot continues; uplink disabled */
	}

	s_config = *cfg;
	s_public_state = (uplink_public_state_t){
	    .state = strcmp(s_config.uplink_mode, "none") == 0
			 ? UPLINK_STATE_OFF
			 : UPLINK_STATE_DISCONNECTED,
	    .last_success_ms = 0,
	    .interval_s = s_config.uplink_interval_s,
	    .last_status_code = 0,
	    .last_error_category = UPLINK_ERR_NONE,
	    .last_error_text = "",
	};
	strlcpy(s_public_state.mode, s_config.uplink_mode,
		sizeof(s_public_state.mode));

	s_state_mutex = xSemaphoreCreateMutex();
	if (s_state_mutex == NULL) {
		ESP_LOGE(TAG, "Failed to create state mutex");
		return ESP_ERR_NO_MEM;
	}

	BaseType_t created = xTaskCreate(uplink_loop, "uplink", TASK_STACK_SIZE,
					 NULL, TASK_PRIORITY, &s_task_handle);
	if (created != pdPASS) {
		ESP_LOGE(TAG, "Failed to create uplink task");
		vSemaphoreDelete(s_state_mutex);
		s_state_mutex = NULL;
		return ESP_ERR_NO_MEM;
	}
	return ESP_OK;
}

uplink_public_state_t uplink_get_state(void)
{
	uplink_public_state_t state = {0};

	if (s_state_mutex == NULL) {
		ESP_LOGW(TAG, "Uplink state not initialized");
		return state;
	}

	xSemaphoreTake(s_state_mutex, portMAX_DELAY);
	state = s_public_state;
	xSemaphoreGive(s_state_mutex);
	return state;
}
