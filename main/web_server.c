#include "web_server.h"

#include "ctype.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "nvs_config.h"
#include "stdlib.h"
#include "string.h"
#include "system_commands.h"

#define TAG	      "web_server"
#define POST_BUF_SIZE 256

static const char *s_form_html =
    "<!DOCTYPE html>"
    "<html><head><meta charset=\"UTF-8\">"
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
    "<title>AuraNode Setup</title></head><body>"
    "<h2>AuraNode WiFi Setup</h2>"
    "<form action=\"/config\" method=\"POST\" "
    "onsubmit=\"document.getElementById('msg').textContent='Saving...'\">"
    "<p>SSID:<br>"
    "<input list=\"ssids\" name=\"ssid\" id=\"ssid\" required "
    "autocomplete=\"off\">"
    "<datalist id=\"ssids\"></datalist></p>"
    "<p>Password:<br><input type=\"password\" name=\"pass\"></p>"
    "<p><input type=\"submit\" value=\"Save & Reboot\"></p>"
    "</form>"
    "<p id=\"msg\"></p>"
    "<script>"
    "fetch('/api/scan').then(r=>r.json()).then(data=>{"
    "const dl=document.getElementById('ssids');"
    "data.forEach(ap=>{const "
    "o=document.createElement('option');o.value=ap.ssid;dl.appendChild(o);});"
    "document.getElementById('msg').textContent='Found '+data.length+' "
    "networks';"
    "}).catch(e=>{document.getElementById('msg').textContent='Scan failed: "
    "'+e;});"
    "</script>"
    "</body></html>";

static const char *s_saved_html =
    "<!DOCTYPE html>"
    "<html><head><meta charset=\"UTF-8\">"
    "<title>AuraNode Setup</title></head><body>"
    "<h2>Settings saved</h2>"
    "<p>Rebooting and connecting to your WiFi...</p>"
    "</body></html>";

static int hex_value(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	return -1;
}

static bool parse_form_field(const char *body, const char *key, char *out,
			     size_t out_len)
{
	const char *p = strstr(body, key);
	const char *end;
	size_t i = 0;

	if (p == NULL)
		return false;

	p += strlen(key);
	if (*p != '=')
		return false;
	p++;

	end = strchr(p, '&');
	if (end == NULL)
		end = p + strlen(p);

	while (p < end && i + 1 < out_len) {
		if (*p == '+') {
			out[i++] = ' ';
		} else if (*p == '%' && (p + 2) < end && hex_value(p[1]) >= 0 &&
			   hex_value(p[2]) >= 0) {
			out[i++] =
			    (char)((hex_value(p[1]) << 4) | hex_value(p[2]));
			p += 2;
		} else {
			out[i++] = *p;
		}
		p++;
	}

	out[i] = '\0';
	return true;
}

static esp_err_t root_get_handler(httpd_req_t *req)
{
	httpd_resp_set_type(req, "text/html");
	return httpd_resp_send(req, s_form_html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t config_post_handler(httpd_req_t *req)
{
	char buf[POST_BUF_SIZE + 1];
	int ret;
	auranode_config_t cfg;
	char ssid[WIFI_SSID_LEN];
	char pass[WIFI_PASS_LEN];

	if (req->content_len > POST_BUF_SIZE) {
		httpd_resp_send_err(req, HTTPD_414_URI_TOO_LONG,
				    "Request too large");
		return ESP_FAIL;
	}

	ret = httpd_req_recv(req, buf, MIN(req->content_len, POST_BUF_SIZE));
	if (ret <= 0) {
		ESP_LOGE(TAG, "Failed to receive POST body");
		httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
				    "Failed to read body");
		return ESP_FAIL;
	}
	buf[ret] = '\0';
	ESP_LOGI(TAG, "Config POST body: %s", buf);

	if (!parse_form_field(buf, "ssid", ssid, sizeof(ssid))) {
		httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing ssid");
		return ESP_FAIL;
	}

	if (ssid[0] == '\0') {
		httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
				    "SSID cannot be empty");
		return ESP_FAIL;
	}

	(void)parse_form_field(buf, "pass", pass, sizeof(pass));

	esp_err_t cfg_err = nvs_config_load(&cfg);
	if (cfg_err != ESP_OK) {
		ESP_LOGW(TAG, "nvs_config_load failed: %s, using defaults",
			 esp_err_to_name(cfg_err));
		nvs_config_load_default(&cfg);
	}

	strlcpy(cfg.wifi_ssid, ssid, sizeof(cfg.wifi_ssid));
	strlcpy(cfg.wifi_pass, pass, sizeof(cfg.wifi_pass));

	cfg_err = nvs_config_save(&cfg);
	if (cfg_err != ESP_OK) {
		char err_body[384];
		const char *err_name = esp_err_to_name(cfg_err);

		ESP_LOGE(TAG, "nvs_config_save failed: %s", err_name);
		httpd_resp_set_status(req, "500 Internal Server Error");
		httpd_resp_set_type(req, "text/html");
		snprintf(err_body, sizeof(err_body),
			 "<!DOCTYPE html>"
			 "<html><head><meta charset=\"UTF-8\">"
			 "<title>AuraNode Setup</title></head><body>"
			 "<h2>Failed to save config</h2>"
			 "<p>NVS error: %s</p>"
			 "<p><a href=\"/\">Go back</a></p>"
			 "</body></html>",
			 err_name);
		return httpd_resp_send(req, err_body, HTTPD_RESP_USE_STRLEN);
	}

	ESP_LOGI(TAG, "Saved WiFi credentials for SSID: %s", cfg.wifi_ssid);
	system_commands_reboot_delay_ms(1000);

	httpd_resp_set_type(req, "text/html");
	return httpd_resp_send(req, s_saved_html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t scan_get_handler(httpd_req_t *req)
{
	wifi_scan_config_t scan_config = {0};
	char chunk[128];
	uint16_t ap_count = 0;
	wifi_ap_record_t *ap_list = NULL;
	esp_err_t err;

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
		int n = snprintf(
		    chunk, sizeof(chunk), "%s{\"ssid\":\"%s\",\"rssi\":%d}",
		    (i > 0) ? "," : "", ap_list[i].ssid, ap_list[i].rssi);
		if (n > 0 && n < (int)sizeof(chunk))
			httpd_resp_sendstr_chunk(req, chunk);
	}
	httpd_resp_sendstr_chunk(req, "]");
	httpd_resp_sendstr_chunk(req, NULL);

	free(ap_list);
	ESP_LOGI(TAG, "Scan returned %u APs", ap_count);
	return ESP_OK;
}

esp_err_t web_server_start(void)
{
	httpd_config_t config = HTTPD_DEFAULT_CONFIG();
	httpd_handle_t server = NULL;

	config.server_port = 80;
	config.task_priority = 4;
	config.stack_size = 8192;
	config.lru_purge_enable = true;

	if (httpd_start(&server, &config) != ESP_OK) {
		ESP_LOGE(TAG, "Failed to start HTTP server");
		return ESP_FAIL;
	}

	httpd_uri_t root_uri = {
	    .uri = "/",
	    .method = HTTP_GET,
	    .handler = root_get_handler,
	    .user_ctx = NULL,
	};
	httpd_register_uri_handler(server, &root_uri);

	httpd_uri_t config_uri = {
	    .uri = "/config",
	    .method = HTTP_POST,
	    .handler = config_post_handler,
	    .user_ctx = NULL,
	};
	httpd_register_uri_handler(server, &config_uri);

	httpd_uri_t scan_uri = {
	    .uri = "/api/scan",
	    .method = HTTP_GET,
	    .handler = scan_get_handler,
	    .user_ctx = NULL,
	};
	httpd_register_uri_handler(server, &scan_uri);

	ESP_LOGI(TAG, "HTTP server started on port %d", config.server_port);
	return ESP_OK;
}
