#include "nvs_config.h"

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "string.h"

#define TAG "nvs_config"

static esp_err_t load_str(nvs_handle_t handle, const char *key, char *out,
			  size_t len, const char *fallback)
{
	esp_err_t err;
	size_t required = len;

	err = nvs_get_str(handle, key, out, &required);
	if (err == ESP_OK)
		return ESP_OK;

	if (err == ESP_ERR_NVS_NOT_FOUND) {
		strlcpy(out, fallback, len);
		return ESP_OK;
	}

	ESP_LOGE(TAG, "Failed to read %s: %s", key, esp_err_to_name(err));
	return err;
}

static esp_err_t load_u16(nvs_handle_t handle, const char *key, uint16_t *out,
			  uint16_t fallback)
{
	esp_err_t err;

	err = nvs_get_u16(handle, key, out);
	if (err == ESP_OK)
		return ESP_OK;

	if (err == ESP_ERR_NVS_NOT_FOUND) {
		*out = fallback;
		return ESP_OK;
	}

	ESP_LOGE(TAG, "Failed to read %s: %s", key, esp_err_to_name(err));
	return err;
}

void nvs_config_load_default(auranode_config_t *cfg)
{
	memset(cfg, 0, sizeof(*cfg));
	strlcpy(cfg->device_name, "auranode", sizeof(cfg->device_name));
	strlcpy(cfg->uplink_mode, "none", sizeof(cfg->uplink_mode));
	cfg->uplink_interval_s = 30;
	cfg->mqtt_port = 1883;
}

esp_err_t nvs_config_init(void)
{
	esp_err_t err = nvs_flash_init();

	if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
	    err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
		ESP_ERROR_CHECK(nvs_flash_erase());
		err = nvs_flash_init();
	}

	if (err != ESP_OK) {
		ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err));
		return err;
	}

	return ESP_OK;
}

esp_err_t nvs_config_load(auranode_config_t *cfg)
{
	nvs_handle_t handle;
	esp_err_t err;

	nvs_config_load_default(cfg);

	err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		ESP_LOGI(TAG, "NVS namespace not found, using defaults");
		return ESP_OK;
	}
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to open NVS namespace: %s",
			 esp_err_to_name(err));
		return err;
	}

	err = load_str(handle, "device_name", cfg->device_name,
		       sizeof(cfg->device_name), cfg->device_name);
	if (err != ESP_OK)
		goto out;

	err = load_str(handle, "wifi_ssid", cfg->wifi_ssid,
		       sizeof(cfg->wifi_ssid), cfg->wifi_ssid);
	if (err != ESP_OK)
		goto out;

	err = load_str(handle, "wifi_pass", cfg->wifi_pass,
		       sizeof(cfg->wifi_pass), cfg->wifi_pass);
	if (err != ESP_OK)
		goto out;

	err = load_str(handle, "uplink_mode", cfg->uplink_mode,
		       sizeof(cfg->uplink_mode), cfg->uplink_mode);
	if (err != ESP_OK)
		goto out;

	err = load_u16(handle, "uplink_intval_s", &cfg->uplink_interval_s,
		       cfg->uplink_interval_s);
	if (err != ESP_OK)
		goto out;

	err = load_str(handle, "tb_host", cfg->tb_host, sizeof(cfg->tb_host),
		       cfg->tb_host);
	if (err != ESP_OK)
		goto out;

	err = load_str(handle, "tb_token", cfg->tb_token, sizeof(cfg->tb_token),
		       cfg->tb_token);
	if (err != ESP_OK)
		goto out;

	err = load_str(handle, "mqtt_host", cfg->mqtt_host,
		       sizeof(cfg->mqtt_host), cfg->mqtt_host);
	if (err != ESP_OK)
		goto out;

	err = load_u16(handle, "mqtt_port", &cfg->mqtt_port, cfg->mqtt_port);
	if (err != ESP_OK)
		goto out;

	err = load_str(handle, "mqtt_user", cfg->mqtt_user,
		       sizeof(cfg->mqtt_user), cfg->mqtt_user);
	if (err != ESP_OK)
		goto out;

	err = load_str(handle, "mqtt_pass", cfg->mqtt_pass,
		       sizeof(cfg->mqtt_pass), cfg->mqtt_pass);
	if (err != ESP_OK)
		goto out;

	err = load_str(handle, "mqtt_topic", cfg->mqtt_topic,
		       sizeof(cfg->mqtt_topic), cfg->mqtt_topic);

out:
	nvs_close(handle);
	return err;
}

esp_err_t nvs_config_save(const auranode_config_t *cfg)
{
	nvs_handle_t handle;
	esp_err_t err;

	err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to open NVS namespace: %s",
			 esp_err_to_name(err));
		return err;
	}

	err = nvs_set_str(handle, "device_name", cfg->device_name);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_str(handle, "wifi_ssid", cfg->wifi_ssid);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_str(handle, "wifi_pass", cfg->wifi_pass);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_str(handle, "uplink_mode", cfg->uplink_mode);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_u16(handle, "uplink_intval_s", cfg->uplink_interval_s);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_str(handle, "tb_host", cfg->tb_host);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_str(handle, "tb_token", cfg->tb_token);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_str(handle, "mqtt_host", cfg->mqtt_host);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_u16(handle, "mqtt_port", cfg->mqtt_port);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_str(handle, "mqtt_user", cfg->mqtt_user);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_str(handle, "mqtt_pass", cfg->mqtt_pass);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_str(handle, "mqtt_topic", cfg->mqtt_topic);
	if (err != ESP_OK)
		goto out;

	err = nvs_commit(handle);

out:
	if (err != ESP_OK)
		ESP_LOGE(TAG, "Failed to save config: %s",
			 esp_err_to_name(err));
	nvs_close(handle);
	return err;
}
