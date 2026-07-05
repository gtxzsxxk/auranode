#include "cert_manager.h"

#include "esp_log.h"
#include "nvs.h"
#include "string.h"

#define TAG	      "cert_manager"
#define NVS_NAMESPACE "storage"

static char s_cert_pem[2048];
static char s_key_pem[2048];

esp_err_t cert_manager_init(void)
{
	nvs_handle_t handle;
	esp_err_t err;
	size_t len;

	err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
	if (err != ESP_OK)
		return err;

	len = sizeof(s_cert_pem);
	err = nvs_get_str(handle, "device_cert", s_cert_pem, &len);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to read device_cert: %s",
			 esp_err_to_name(err));
		nvs_close(handle);
		return err;
	}

	len = sizeof(s_key_pem);
	err = nvs_get_str(handle, "device_key", s_key_pem, &len);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to read device_key: %s",
			 esp_err_to_name(err));
		nvs_close(handle);
		return err;
	}

	nvs_close(handle);
	ESP_LOGI(TAG, "Device certificate loaded");
	return ESP_OK;
}

const char *cert_manager_get_cert_pem(void)
{
	return s_cert_pem;
}

const char *cert_manager_get_key_pem(void)
{
	return s_key_pem;
}
