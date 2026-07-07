#include "web_server.h"

#include "cert_manager.h"
#include "config_manager.h"
#include "ctype.h"
#include "esp_http_server.h"
#include "esp_https_server.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "form_field.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"
#include "nvs_config.h"
#include "sensor_state.h"
#include "stdlib.h"
#include "string.h"
#include "strings.h"
#include "system_commands.h"
#include "time_utils.h"
#include "wifi_manager.h"

#define TAG		   "web_server"
#define POST_BUF_SIZE	   2048
#define MAX_SESSIONS	   4
#define SESSION_LEN	   32
#define SESSION_TIMEOUT_MS (30 * 60 * 1000ULL)

typedef struct {
	char sid[SESSION_LEN + 1];
	uint32_t created_ms;
	bool active;
} session_t;

static session_t s_sessions[MAX_SESSIONS];
static httpd_handle_t s_server;
static SemaphoreHandle_t s_sessions_mutex;

static void generate_session_id(char *out, size_t len)
{
	static const char hex[] = "0123456789abcdef";

	for (size_t i = 0; i < len; i++) {
		uint8_t r = esp_random() & 0xff;
		out[i] = hex[r % 16];
	}
	out[len] = '\0';
}

static const char *create_session(void)
{
	const char *sid = NULL;
	int active_count = 0;

	xSemaphoreTake(s_sessions_mutex, portMAX_DELAY);
	for (int i = 0; i < MAX_SESSIONS; i++) {
		if (s_sessions[i].active)
			active_count++;
		if (!s_sessions[i].active) {
			s_sessions[i].active = true;
			generate_session_id(s_sessions[i].sid, SESSION_LEN);
			s_sessions[i].created_ms = (uint32_t)time_ms();
			sid = s_sessions[i].sid;
			active_count++;
			break;
		}
	}
	xSemaphoreGive(s_sessions_mutex);
	ESP_LOGW(TAG, "Create session: active=%d/%d, new_sid=%s", active_count,
		 MAX_SESSIONS, sid ? "yes" : "none");
	return sid;
}

static bool validate_session(const char *sid)
{
	bool valid = false;

	if (sid == NULL || sid[0] == '\0')
		return false;

	ESP_LOGW(TAG, "Validating session");
	xSemaphoreTake(s_sessions_mutex, portMAX_DELAY);
	for (int i = 0; i < MAX_SESSIONS; i++) {
		if (s_sessions[i].active &&
		    strcmp(s_sessions[i].sid, sid) == 0) {
			uint32_t now_ms = (uint32_t)time_ms();
			if ((uint32_t)(now_ms - s_sessions[i].created_ms) >
			    SESSION_TIMEOUT_MS) {
				s_sessions[i].active = false;
				ESP_LOGW(TAG, "Session expired");
			} else {
				valid = true;
				s_sessions[i].created_ms = now_ms;
			}
			break;
		}
	}
	xSemaphoreGive(s_sessions_mutex);
	return valid;
}

static bool session_extract_sid(const char *cookie, char *out, size_t out_len);
static bool parse_bool_field(const char *body, const char *key, bool *out);
static bool field_value_len(const char *body, const char *key, size_t *len);

static bool is_authenticated(httpd_req_t *req)
{
	char cookie[256];
	if (httpd_req_get_hdr_value_str(req, "Cookie", cookie,
					sizeof(cookie)) != ESP_OK) {
		ESP_LOGW(TAG, "Auth failed for %s: no Cookie header", req->uri);
		return false;
	}

	char sid[SESSION_LEN + 1];
	if (!session_extract_sid(cookie, sid, sizeof(sid))) {
		ESP_LOGW(TAG, "Auth failed for %s: no sid in cookie (%s)",
			 req->uri, cookie);
		return false;
	}

	if (!validate_session(sid)) {
		ESP_LOGW(TAG, "Auth failed for %s: sid not found or expired",
			 req->uri);
		return false;
	}

	return true;
}

static esp_err_t require_auth(httpd_req_t *req)
{
	if (!is_authenticated(req))
		return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED,
					   "Unauthorized");
	return ESP_OK;
}

static void set_session_cookie(httpd_req_t *req, const char *sid)
{
	char cookie[128];

	snprintf(cookie, sizeof(cookie),
		 "sid=%s; Path=/api/; Max-Age=1800; Secure; HttpOnly; "
		 "SameSite=Strict",
		 sid);
	httpd_resp_set_hdr(req, "Set-Cookie", cookie);

	/* Clear any stale session cookie left by older firmware at Path=/ */
	httpd_resp_set_hdr(
	    req, "Set-Cookie",
	    "sid=; Path=/; Max-Age=0; Secure; HttpOnly; SameSite=Strict");
}

#define RATE_LIMIT_MAX_CLIENTS	8
#define RATE_LIMIT_WINDOW_MS	10000
#define RATE_LIMIT_MAX_REQUESTS 20

typedef struct {
	uint32_t ip_addr;
	uint32_t window_start_ms;
	uint32_t count;
	bool used;
} rate_limit_entry_t;

static rate_limit_entry_t s_rate_table[RATE_LIMIT_MAX_CLIENTS];

static bool rate_limit_check(httpd_req_t *req)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	int sockfd = httpd_req_to_sockfd(req);

	if (getpeername(sockfd, (struct sockaddr *)&addr, &len) != 0)
		return true;

	uint32_t ip = addr.sin_addr.s_addr;
	uint32_t now = (uint32_t)time_ms();
	int oldest_idx = 0;
	uint32_t oldest_time = UINT32_MAX;

	for (int i = 0; i < RATE_LIMIT_MAX_CLIENTS; i++) {
		if (!s_rate_table[i].used) {
			s_rate_table[i].used = true;
			s_rate_table[i].ip_addr = ip;
			s_rate_table[i].window_start_ms = now;
			s_rate_table[i].count = 1;
			return true;
		}
		if (s_rate_table[i].ip_addr == ip) {
			if (now - s_rate_table[i].window_start_ms >
			    RATE_LIMIT_WINDOW_MS) {
				s_rate_table[i].window_start_ms = now;
				s_rate_table[i].count = 1;
			} else {
				s_rate_table[i].count++;
			}
			return s_rate_table[i].count <= RATE_LIMIT_MAX_REQUESTS;
		}
		if (s_rate_table[i].window_start_ms < oldest_time) {
			oldest_time = s_rate_table[i].window_start_ms;
			oldest_idx = i;
		}
	}

	/* Table full: evict oldest. */
	s_rate_table[oldest_idx].ip_addr = ip;
	s_rate_table[oldest_idx].window_start_ms = now;
	s_rate_table[oldest_idx].count = 1;
	return true;
}

static esp_err_t rate_limit_response(httpd_req_t *req)
{
	httpd_resp_set_status(req, "429 Too Many Requests");
	return httpd_resp_sendstr(req, "Rate limited");
}

extern const uint8_t index_html_gz_start[] asm("_binary_index_html_gz_start");
extern const uint8_t index_html_gz_end[] asm("_binary_index_html_gz_end");

static const char *s_saved_html =
    "<!DOCTYPE html>"
    "<html><head><meta charset=\"UTF-8\">"
    "<title>AuraNode Setup</title></head><body>"
    "<h2>Settings saved</h2>"
    "<p>Rebooting and connecting to your WiFi...</p>"
    "</body></html>";

static void json_escape(char *out, size_t out_len, const char *in)
{
	size_t i = 0;
	size_t j = 0;

	if (out_len == 0)
		return;

	while (in[j] != '\0' && i + 1 < out_len) {
		char c = in[j++];
		const char *esc = NULL;

		switch (c) {
		case '"':
			esc = "\\\"";
			break;
		case '\\':
			esc = "\\\\";
			break;
		case '\b':
			esc = "\\b";
			break;
		case '\f':
			esc = "\\f";
			break;
		case '\n':
			esc = "\\n";
			break;
		case '\r':
			esc = "\\r";
			break;
		case '\t':
			esc = "\\t";
			break;
		default:
			break;
		}

		if (esc != NULL) {
			if (i + 2 >= out_len)
				break;
			out[i++] = esc[0];
			out[i++] = esc[1];
		} else if ((unsigned char)c < 0x20) {
			if (i + 6 >= out_len)
				break;
			snprintf(&out[i], 7, "\\u%04x", (unsigned char)c);
			i += 6;
		} else {
			out[i++] = c;
		}
	}
	out[i] = '\0';
}

static bool session_extract_sid(const char *cookie, char *out, size_t out_len)
{
	const char *key = "sid";
	size_t key_len = strlen(key);
	const char *p = cookie;

	if (cookie == NULL || out == NULL || out_len == 0)
		return false;

	while (p != NULL) {
		while (*p == ' ' || *p == '\t')
			p++;

		if (strncmp(p, "sid=", key_len + 1) == 0) {
			p += key_len + 1;
			size_t i = 0;
			while (*p != '\0' && *p != ';' && i + 1 < out_len)
				out[i++] = *p++;
			out[i] = '\0';
			return true;
		}

		p = strchr(p, ';');
		if (p != NULL)
			p++;
	}

	return false;
}

static bool parse_bool_field(const char *body, const char *key, bool *out)
{
	form_field_t field;
	char buf[16];
	const char *p;
	size_t len;

	if (out == NULL)
		return false;

	if (!form_field_find(body, key, &field) || !field.found)
		return false;

	if (!form_field_decode(&field, buf, sizeof(buf)))
		return false;

	p = buf;
	while (isspace((unsigned char)*p))
		p++;
	len = strlen(p);
	while (len > 0 && isspace((unsigned char)p[len - 1]))
		len--;

	if (len == 2 && strncasecmp(p, "on", len) == 0) {
		*out = true;
		return true;
	}
	if (len == 4 && strncasecmp(p, "true", len) == 0) {
		*out = true;
		return true;
	}
	if (len == 1 && p[0] == '1') {
		*out = true;
		return true;
	}

	if (len == 3 && strncasecmp(p, "off", len) == 0) {
		*out = false;
		return true;
	}
	if (len == 5 && strncasecmp(p, "false", len) == 0) {
		*out = false;
		return true;
	}
	if (len == 1 && p[0] == '0') {
		*out = false;
		return true;
	}

	ESP_LOGW(TAG, "Invalid boolean value for %s", key);
	return false;
}

static bool field_value_len(const char *body, const char *key, size_t *len)
{
	form_field_t field;

	if (len == NULL)
		return false;

	if (!form_field_find(body, key, &field) || !field.found)
		return false;

	return form_field_len(&field, len);
}

#define WIFI_SSID_MAX_LEN   (WIFI_SSID_LEN - 1)
#define WIFI_PASS_MAX_LEN   (WIFI_PASS_LEN - 1)
#define UPLINK_NAME_MAX_LEN (UPLINK_DEVICE_NAME_LEN - 1)
#define HOST_MAX_LEN	    (HOST_LEN - 1)
#define TOPIC_MAX_LEN	    (TOPIC_LEN - 1)
#define USER_MAX_LEN	    (USER_LEN - 1)
#define URL_MAX_LEN	    (URL_LEN - 1)

static bool parse_form_field(const char *body, const char *key, char *out,
			     size_t out_len)
{
	form_field_t field;

	if (out == NULL || out_len == 0)
		return false;

	if (!form_field_find(body, key, &field) || !field.found)
		return false;

	return form_field_decode(&field, out, out_len);
}

static bool field_too_long(const char *body, const char *key, size_t max_len)
{
	size_t len;

	if (!field_value_len(body, key, &len))
		return false;
	return len > max_len;
}

static bool validate_config_lengths(httpd_req_t *req, const char *body)
{
	const struct {
		const char *key;
		size_t max_len;
	} checks[] = {
	    {"wifi_ssid", WIFI_SSID_MAX_LEN},
	    {"wifi_pass", WIFI_PASS_MAX_LEN},
	    {"uplink_device_name", UPLINK_NAME_MAX_LEN},
	    {"mqtt_host", HOST_MAX_LEN},
	    {"mqtt_user", USER_MAX_LEN},
	    {"mqtt_pass", WIFI_PASS_MAX_LEN},
	    {"mqtt_topic", TOPIC_MAX_LEN},
	    {"http_url", URL_MAX_LEN},
	};

	for (size_t i = 0; i < sizeof(checks) / sizeof(checks[0]); i++) {
		if (field_too_long(body, checks[i].key, checks[i].max_len)) {
			httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
					    "Field too long");
			return false;
		}
	}
	return true;
}

static esp_err_t root_get_handler(httpd_req_t *req)
{
	if (!rate_limit_check(req))
		return rate_limit_response(req);

	/*
	 * The root endpoint serves the single-page setup dashboard. It must be
	 * publicly accessible so the user can load the login UI on the first
	 * visit; only the REST API endpoints require session authentication.
	 */
	httpd_resp_set_type(req, "text/html");
	httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
	return httpd_resp_send(req, (const char *)index_html_gz_start,
			       index_html_gz_end - index_html_gz_start);
}

static esp_err_t read_post_body(httpd_req_t *req, char *buf, size_t buf_size)
{
	int ret;

	if (req->content_len > buf_size - 1) {
		httpd_resp_send_err(req, HTTPD_414_URI_TOO_LONG,
				    "Request too large");
		return ESP_FAIL;
	}

	int remaining = req->content_len;
	int total = 0;
	while (remaining > 0) {
		ret = httpd_req_recv(req, buf + total, remaining);
		if (ret <= 0) {
			ESP_LOGE(TAG, "Failed to receive POST body");
			httpd_resp_send_err(req,
					    HTTPD_500_INTERNAL_SERVER_ERROR,
					    "Failed to read body");
			return ESP_FAIL;
		}
		total += ret;
		remaining -= ret;
	}
	buf[total] = '\0';
	return ESP_OK;
}

static void update_config_from_body(auranode_config_t *cfg, const char *body)
{
	char tmp[URL_LEN] = {0};

	if (parse_form_field(body, "uplink_device_name", tmp, sizeof(tmp)))
		strlcpy(cfg->uplink_device_name, tmp,
			sizeof(cfg->uplink_device_name));

	if (parse_form_field(body, "wifi_ssid", tmp, sizeof(tmp)))
		strlcpy(cfg->wifi_ssid, tmp, sizeof(cfg->wifi_ssid));

	if (parse_form_field(body, "wifi_pass", tmp, sizeof(tmp)))
		strlcpy(cfg->wifi_pass, tmp, sizeof(cfg->wifi_pass));

	if (parse_form_field(body, "uplink_mode", tmp, sizeof(tmp)))
		strlcpy(cfg->uplink_mode, tmp, sizeof(cfg->uplink_mode));

	if (parse_form_field(body, "uplink_interval_s", tmp, sizeof(tmp))) {
		unsigned long val = strtoul(tmp, NULL, 10);
		if (val > 0 && val <= 3600)
			cfg->uplink_interval_s = (uint16_t)val;
	}

	if (parse_form_field(body, "mqtt_host", tmp, sizeof(tmp)))
		strlcpy(cfg->mqtt_host, tmp, sizeof(cfg->mqtt_host));

	if (parse_form_field(body, "mqtt_port", tmp, sizeof(tmp))) {
		unsigned long val = strtoul(tmp, NULL, 10);
		if (val > 0 && val <= 65535)
			cfg->mqtt_port = (uint16_t)val;
	}

	if (parse_form_field(body, "mqtt_user", tmp, sizeof(tmp)))
		strlcpy(cfg->mqtt_user, tmp, sizeof(cfg->mqtt_user));

	if (parse_form_field(body, "mqtt_pass", tmp, sizeof(tmp)) &&
	    tmp[0] != '\0')
		strlcpy(cfg->mqtt_pass, tmp, sizeof(cfg->mqtt_pass));

	if (parse_form_field(body, "mqtt_topic", tmp, sizeof(tmp)))
		strlcpy(cfg->mqtt_topic, tmp, sizeof(cfg->mqtt_topic));

	if (parse_form_field(body, "http_url", tmp, sizeof(tmp)))
		strlcpy(cfg->http_url, tmp, sizeof(cfg->http_url));

	bool insecure;
	if (parse_bool_field(body, "http_insecure", &insecure))
		cfg->http_insecure = insecure;
}

static esp_err_t config_post_handler(httpd_req_t *req)
{
	if (!rate_limit_check(req))
		return rate_limit_response(req);

	char buf[POST_BUF_SIZE + 1];
	auranode_config_t cfg;
	char ssid[WIFI_SSID_LEN];
	esp_err_t err = require_auth(req);

	if (err != ESP_OK)
		return err;

	if (read_post_body(req, buf, sizeof(buf)) != ESP_OK)
		return ESP_FAIL;

	if (!validate_config_lengths(req, buf))
		return ESP_FAIL;

	if (!parse_form_field(buf, "ssid", ssid, sizeof(ssid)) ||
	    ssid[0] == '\0') {
		httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
				    "SSID cannot be empty");
		return ESP_FAIL;
	}

	if (nvs_config_load(&cfg) != ESP_OK)
		nvs_config_load_default(&cfg);

	strlcpy(cfg.wifi_ssid, ssid, sizeof(cfg.wifi_ssid));
	(void)parse_form_field(buf, "pass", cfg.wifi_pass,
			       sizeof(cfg.wifi_pass));

	if (nvs_config_save(&cfg) != ESP_OK) {
		httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
				    "Failed to save config");
		return ESP_FAIL;
	}

	ESP_LOGI(TAG, "Saved WiFi credentials for SSID: %s", cfg.wifi_ssid);
	system_commands_reboot_delay_ms(1000);

	httpd_resp_set_type(req, "text/html");
	return httpd_resp_send(req, s_saved_html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t api_config_post_handler(httpd_req_t *req)
{
	if (!rate_limit_check(req))
		return rate_limit_response(req);

	char buf[POST_BUF_SIZE + 1];
	auranode_config_t cfg;
	esp_err_t err = require_auth(req);

	if (err != ESP_OK)
		return err;

	if (read_post_body(req, buf, sizeof(buf)) != ESP_OK)
		return ESP_FAIL;

	if (nvs_config_load(&cfg) != ESP_OK)
		nvs_config_load_default(&cfg);

	update_config_from_body(&cfg, buf);

	if (!validate_config_lengths(req, buf))
		return ESP_FAIL;

	form_field_t ssid_field;
	bool ssid_present =
	    form_field_find(buf, "wifi_ssid", &ssid_field) && ssid_field.found;
	if (ssid_present && cfg.wifi_ssid[0] == '\0') {
		httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
				    "SSID cannot be empty");
		return ESP_FAIL;
	}

	if (nvs_config_save(&cfg) != ESP_OK) {
		httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
				    "Failed to save config");
		return ESP_FAIL;
	}

	ESP_LOGI(TAG, "Saved configuration");
	system_commands_reboot_delay_ms(1000);

	return httpd_resp_sendstr(req, "Saved");
}

static esp_err_t data_get_handler(httpd_req_t *req)
{
	if (!rate_limit_check(req))
		return rate_limit_response(req);

	sensor_data_t data;
	char json[128];
	esp_err_t err = require_auth(req);

	if (err != ESP_OK)
		return err;

	xSemaphoreTake(g_sensor_data_mutex, portMAX_DELAY);
	data = g_sensor_data;
	xSemaphoreGive(g_sensor_data_mutex);

	snprintf(json, sizeof(json),
		 "{\"co2_ppm\":%u,\"temperature_c\":%.1f,\"rh_pct\":%.1f,"
		 "\"ready\":%s}",
		 data.co2_ppm, data.temperature_c, data.rh_pct,
		 data.ready ? "true" : "false");

	httpd_resp_set_type(req, "application/json");
	return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t network_get_handler(httpd_req_t *req)
{
	if (!rate_limit_check(req))
		return rate_limit_response(req);

	network_state_t net;
	const char *mode;
	char json[512];
	esp_err_t err = require_auth(req);

	if (err != ESP_OK)
		return err;

	char esc_ap_ssid[WIFI_SSID_LEN * 2 + 1];
	char esc_sta_ssid[WIFI_SSID_LEN * 2 + 1];
	char esc_sta_ip[16 * 2 + 1];
	char esc_hostname[WIFI_SSID_LEN * 2 + 1];

	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	net = g_network_state;
	xSemaphoreGive(g_network_state_mutex);

	if (net.ap_active && net.sta_connected)
		mode = "APSTA";
	else if (net.ap_active)
		mode = "AP";
	else if (net.sta_connected)
		mode = "STA";
	else
		mode = "OFF";

	net.rssi = wifi_manager_get_rssi();

	json_escape(esc_ap_ssid, sizeof(esc_ap_ssid), net.ap_ssid);
	json_escape(esc_sta_ssid, sizeof(esc_sta_ssid), net.sta_ssid);
	json_escape(esc_sta_ip, sizeof(esc_sta_ip), net.sta_ip);
	json_escape(esc_hostname, sizeof(esc_hostname), net.ap_ssid);

	snprintf(json, sizeof(json),
		 "{\"mode\":\"%s\",\"ap_ssid\":\"%s\",\"sta_ssid\":\"%s\","
		 "\"sta_ip\":\"%s\",\"rssi\":%d,\"ap_client_count\":%u,"
		 "\"hostname\":\"%s\"}",
		 mode, esc_ap_ssid, esc_sta_ssid, esc_sta_ip, net.rssi,
		 net.ap_client_count, esc_hostname);

	httpd_resp_set_type(req, "application/json");
	return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t config_get_handler(httpd_req_t *req)
{
	int64_t t0 = time_ms();

	if (!rate_limit_check(req))
		return rate_limit_response(req);
	int64_t t_after_rl = time_ms();

	auranode_config_t cfg;
	char json[1024];
	esp_err_t err = require_auth(req);
	int64_t t_after_auth = time_ms();

	if (err != ESP_OK)
		return err;

	char esc_uplink_device_name[UPLINK_DEVICE_NAME_LEN * 2 + 1];
	char esc_wifi_ssid[WIFI_SSID_LEN * 2 + 1];
	char esc_uplink_mode[16 * 2 + 1];
	char esc_mqtt_host[HOST_LEN * 2 + 1];
	char esc_http_url[URL_LEN * 2 + 1];
	char esc_mqtt_user[USER_LEN * 2 + 1];
	char esc_mqtt_topic[TOPIC_LEN * 2 + 1];

	if (nvs_config_load(&cfg) != ESP_OK)
		nvs_config_load_default(&cfg);
	int64_t t_after_load = time_ms();

	json_escape(esc_uplink_device_name, sizeof(esc_uplink_device_name),
		    cfg.uplink_device_name);
	json_escape(esc_wifi_ssid, sizeof(esc_wifi_ssid), cfg.wifi_ssid);
	json_escape(esc_uplink_mode, sizeof(esc_uplink_mode), cfg.uplink_mode);
	json_escape(esc_mqtt_host, sizeof(esc_mqtt_host), cfg.mqtt_host);
	json_escape(esc_http_url, sizeof(esc_http_url), cfg.http_url);
	json_escape(esc_mqtt_user, sizeof(esc_mqtt_user), cfg.mqtt_user);
	json_escape(esc_mqtt_topic, sizeof(esc_mqtt_topic), cfg.mqtt_topic);
	int64_t t_after_escape = time_ms();

	snprintf(json, sizeof(json),
		 "{\"uplink_device_name\":\"%s\",\"wifi_ssid\":\"%s\",\"uplink_"
		 "mode\":\"%s\",\"uplink_interval_s\":%u,\"mqtt_host\":\"%s\","
		 "\"mqtt_"
		 "port\":%u,\"mqtt_user\":\"%s\",\"mqtt_topic\":\"%s\",\"http_"
		 "url\":\"%s\",\"http_"
		 "insecure\":%s}",
		 esc_uplink_device_name, esc_wifi_ssid, esc_uplink_mode,
		 cfg.uplink_interval_s, esc_mqtt_host, cfg.mqtt_port,
		 esc_mqtt_user, esc_mqtt_topic, esc_http_url,
		 cfg.http_insecure ? "true" : "false");
	int64_t t_after_json = time_ms();

	httpd_resp_set_type(req, "application/json");
	esp_err_t ret = httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
	int64_t t_done = time_ms();

	ESP_LOGW(
	    TAG,
	    "/api/config timing total=%lld ms: rl=%lld auth=%lld load=%lld "
	    "escape=%lld json=%lld send=%lld",
	    t_done - t0, t_after_rl - t0, t_after_auth - t_after_rl,
	    t_after_load - t_after_auth, t_after_escape - t_after_load,
	    t_after_json - t_after_escape, t_done - t_after_json);
	return ret;
}

static esp_err_t scan_get_handler(httpd_req_t *req)
{
	if (!rate_limit_check(req))
		return rate_limit_response(req);

	wifi_scan_config_t scan_config = {0};
	char chunk[160];
	char esc_ssid[WIFI_SSID_LEN * 2 + 1];
	uint16_t ap_count = 0;
	wifi_ap_record_t *ap_list = NULL;
	esp_err_t err = require_auth(req);

	if (err != ESP_OK)
		return err;

	scan_config.show_hidden = true;
	scan_config.scan_type = WIFI_SCAN_TYPE_ACTIVE;

	err = esp_wifi_scan_start(&scan_config, true);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Scan start failed: %s", esp_err_to_name(err));
		httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
				    "Scan start failed");
		return ESP_FAIL;
	}

	err = esp_wifi_scan_get_ap_num(&ap_count);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Scan get count failed: %s",
			 esp_err_to_name(err));
		ap_count = 0;
	}

	if (ap_count > 0) {
		ap_list = malloc(sizeof(wifi_ap_record_t) * ap_count);
		if (ap_list == NULL) {
			ap_count = 0;
		} else {
			err = esp_wifi_scan_get_ap_records(&ap_count, ap_list);
			if (err != ESP_OK)
				ap_count = 0;
		}
	}

	httpd_resp_set_type(req, "application/json");
	httpd_resp_sendstr_chunk(req, "[");
	for (uint16_t i = 0; i < ap_count; i++) {
		int n;

		json_escape(esc_ssid, sizeof(esc_ssid),
			    (const char *)ap_list[i].ssid);
		n = snprintf(chunk, sizeof(chunk),
			     "%s{\"ssid\":\"%s\",\"rssi\":%d}",
			     (i > 0) ? "," : "", esc_ssid, ap_list[i].rssi);
		if (n > 0 && n < (int)sizeof(chunk))
			httpd_resp_sendstr_chunk(req, chunk);
	}
	httpd_resp_sendstr_chunk(req, "]");
	httpd_resp_sendstr_chunk(req, NULL);

	free(ap_list);
	ESP_LOGI(TAG, "Scan returned %u APs", ap_count);
	return ESP_OK;
}

static esp_err_t reset_post_handler(httpd_req_t *req)
{
	if (!rate_limit_check(req))
		return rate_limit_response(req);

	esp_err_t err = require_auth(req);

	if (err != ESP_OK)
		return err;

	system_commands_factory_reset();
	return httpd_resp_sendstr(req, "Reset requested");
}

static esp_err_t reboot_post_handler(httpd_req_t *req)
{
	if (!rate_limit_check(req))
		return rate_limit_response(req);

	esp_err_t err = require_auth(req);

	if (err != ESP_OK)
		return err;

	system_commands_reboot_delay_ms(1000);
	return httpd_resp_sendstr(req, "Rebooting");
}

static esp_err_t api_login_post_handler(httpd_req_t *req)
{
	if (!rate_limit_check(req))
		return rate_limit_response(req);

	char buf[POST_BUF_SIZE + 1];

	if (read_post_body(req, buf, sizeof(buf)) != ESP_OK)
		return ESP_FAIL;

	size_t pw_len;
	if (!field_value_len(buf, "password", &pw_len) ||
	    pw_len != AP_PASSWORD_LEN - 1) {
		ESP_LOGW(TAG, "Login rejected: password length %u, expected %u",
			 (unsigned int)pw_len,
			 (unsigned int)(AP_PASSWORD_LEN - 1));
		return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED,
					   "Invalid password");
	}

	char password[AP_PASSWORD_LEN];
	if (!parse_form_field(buf, "password", password, sizeof(password)))
		return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
					   "Missing password");

	const char *expected = config_manager_get_ap_password();
	if (strcmp(password, expected) != 0) {
		ESP_LOGW(TAG, "Login rejected: password mismatch");
		return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED,
					   "Invalid password");
	}

	const char *sid = create_session();
	if (sid == NULL)
		return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
					   "Session full");

	ESP_LOGW(TAG, "Login successful, session created (slot active)");
	set_session_cookie(req, sid);
	return httpd_resp_sendstr(req, "OK");
}

static esp_err_t api_logout_post_handler(httpd_req_t *req)
{
	if (!rate_limit_check(req))
		return rate_limit_response(req);

	char cookie[256];

	if (httpd_req_get_hdr_value_str(req, "Cookie", cookie,
					sizeof(cookie)) == ESP_OK) {
		char sid[SESSION_LEN + 1];

		if (session_extract_sid(cookie, sid, sizeof(sid))) {
			xSemaphoreTake(s_sessions_mutex, portMAX_DELAY);
			for (int i = 0; i < MAX_SESSIONS; i++) {
				if (s_sessions[i].active &&
				    strcmp(s_sessions[i].sid, sid) == 0) {
					s_sessions[i].active = false;
					break;
				}
			}
			xSemaphoreGive(s_sessions_mutex);
		}
	}

	httpd_resp_set_hdr(
	    req, "Set-Cookie",
	    "sid=; Path=/api/; Secure; HttpOnly; SameSite=Strict; Max-Age=0");
	httpd_resp_set_hdr(
	    req, "Set-Cookie",
	    "sid=; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=0");
	return httpd_resp_sendstr(req, "OK");
}

static esp_err_t register_uri(httpd_handle_t server, const char *uri,
			      httpd_method_t method,
			      esp_err_t (*handler)(httpd_req_t *req))
{
	httpd_uri_t config = {
	    .uri = uri,
	    .method = method,
	    .handler = handler,
	    .user_ctx = NULL,
	};
	esp_err_t err = httpd_register_uri_handler(server, &config);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to register %s: %s", uri,
			 esp_err_to_name(err));
	}
	return err;
}

esp_err_t web_server_start(void)
{
	httpd_ssl_config_t config = HTTPD_SSL_CONFIG_DEFAULT();
	httpd_handle_t server = NULL;

	esp_log_level_set(TAG, ESP_LOG_INFO);

	config.servercert = (const uint8_t *)cert_manager_get_cert_pem();
	config.servercert_len = strlen(cert_manager_get_cert_pem()) + 1;
	config.prvtkey_pem = (const uint8_t *)cert_manager_get_key_pem();
	config.prvtkey_len = strlen(cert_manager_get_key_pem()) + 1;
	config.port_secure = 443;
	config.httpd.task_priority = 4;
	config.httpd.stack_size = 8192;
	config.httpd.lru_purge_enable = true;
	config.httpd.max_uri_handlers = 12;

	s_sessions_mutex = xSemaphoreCreateMutex();
	if (s_sessions_mutex == NULL) {
		ESP_LOGE(TAG, "Failed to create sessions mutex");
		return ESP_ERR_NO_MEM;
	}

	if (httpd_ssl_start(&server, &config) != ESP_OK) {
		ESP_LOGE(TAG, "Failed to start HTTPS server");
		vSemaphoreDelete(s_sessions_mutex);
		s_sessions_mutex = NULL;
		return ESP_FAIL;
	}

	s_server = server;

	esp_err_t reg_err = ESP_OK;
	if (reg_err == ESP_OK)
		reg_err = register_uri(server, "/", HTTP_GET, root_get_handler);
	if (reg_err == ESP_OK)
		reg_err = register_uri(server, "/config", HTTP_POST,
				       config_post_handler);
	if (reg_err == ESP_OK)
		reg_err = register_uri(server, "/api/data", HTTP_GET,
				       data_get_handler);
	if (reg_err == ESP_OK)
		reg_err = register_uri(server, "/api/network", HTTP_GET,
				       network_get_handler);
	if (reg_err == ESP_OK)
		reg_err = register_uri(server, "/api/config", HTTP_GET,
				       config_get_handler);
	if (reg_err == ESP_OK)
		reg_err = register_uri(server, "/api/config", HTTP_POST,
				       api_config_post_handler);
	if (reg_err == ESP_OK)
		reg_err = register_uri(server, "/api/scan", HTTP_GET,
				       scan_get_handler);
	if (reg_err == ESP_OK)
		reg_err = register_uri(server, "/api/reset", HTTP_POST,
				       reset_post_handler);
	if (reg_err == ESP_OK)
		reg_err = register_uri(server, "/api/reboot", HTTP_POST,
				       reboot_post_handler);
	if (reg_err == ESP_OK)
		reg_err = register_uri(server, "/api/login", HTTP_POST,
				       api_login_post_handler);
	if (reg_err == ESP_OK)
		reg_err = register_uri(server, "/api/logout", HTTP_POST,
				       api_logout_post_handler);

	if (reg_err != ESP_OK) {
		httpd_ssl_stop(server);
		s_server = NULL;
		vSemaphoreDelete(s_sessions_mutex);
		s_sessions_mutex = NULL;
		return ESP_FAIL;
	}

	ESP_LOGI(TAG, "HTTPS server started on port %d", config.port_secure);
	return ESP_OK;
}

void web_server_stop(void)
{
	if (s_server != NULL) {
		httpd_ssl_stop(s_server);
		s_server = NULL;
	}
	if (s_sessions_mutex != NULL) {
		vSemaphoreDelete(s_sessions_mutex);
		s_sessions_mutex = NULL;
	}
}
