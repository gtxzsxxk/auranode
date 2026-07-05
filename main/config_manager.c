#include "config_manager.h"

#include "esp_log.h"
#include "esp_random.h"
#include "nvs.h"
#include "string.h"

#define TAG	      "config_manager"
#define NVS_NAMESPACE "storage"

static const char s_charset[] = "abcdefghjkmnpqrstuvwxyz23456789";
static char s_ap_password[AP_PASSWORD_LEN];

bool config_manager_is_ap_password_set(void)
{
	return s_ap_password[0] != '\0';
}

static void random_password(char *out, size_t len)
{
	for (size_t i = 0; i < len - 1; i++) {
		uint32_t r = esp_random();
		out[i] = s_charset[r % (sizeof(s_charset) - 1)];
	}
	out[len - 1] = '\0';
}

esp_err_t config_manager_load_ap_password(void)
{
	nvs_handle_t handle;
	esp_err_t err;
	size_t len = sizeof(s_ap_password);

	err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
	if (err != ESP_OK)
		return err;

	err = nvs_get_str(handle, "ap_password", s_ap_password, &len);
	nvs_close(handle);
	return err;
}

esp_err_t config_manager_generate_ap_password(void)
{
	nvs_handle_t handle;
	esp_err_t err;

	random_password(s_ap_password, sizeof(s_ap_password));

	err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
	if (err != ESP_OK)
		return err;

	err = nvs_set_str(handle, "ap_password", s_ap_password);
	if (err == ESP_OK)
		err = nvs_commit(handle);

	nvs_close(handle);
	if (err == ESP_OK) {
		ESP_LOGI(TAG, "Generated AP password");
	} else {
		ESP_LOGE(TAG, "Failed to save AP password: %s",
			 esp_err_to_name(err));
	}
	return err;
}

const char *config_manager_get_ap_password(void)
{
	return s_ap_password;
}
