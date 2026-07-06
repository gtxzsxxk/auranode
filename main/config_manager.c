#include "config_manager.h"

#include "esp_log.h"
#include "esp_random.h"
#include "nvs.h"
#include "string.h"

#define TAG	      "config_manager"
#define NVS_NAMESPACE "storage"

static char s_ap_password[AP_PASSWORD_LEN];

bool config_manager_is_ap_password_set(void)
{
	return s_ap_password[0] != '\0';
}

/*
 * Generate an 8-character password: four identical letters (same case) plus
 * four random digits.  The letter and case are chosen from one 32-bit random
 * value; each digit gets its own random value.  Examples: AAAA1234, cccc5678.
 */
static void random_password(char *out, size_t len)
{
	uint32_t r = esp_random();
	char letter;

	if (r & 1) {
		letter = 'A' + (char)((r >> 1) % 26);
	} else {
		letter = 'a' + (char)((r >> 1) % 26);
	}

	out[0] = letter;
	out[1] = letter;
	out[2] = letter;
	out[3] = letter;

	for (size_t i = 4; i < len - 1; i++)
		out[i] = '0' + (char)(esp_random() % 10);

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

	/*
	 * If the stored password is missing, longer than the current buffer, or
	 * does not match the current rule length, treat it as missing so a new
	 * password is generated.  This handles firmware updates that change
	 * AP_PASSWORD_LEN or the password format.
	 */
	if (err == ESP_OK && strlen(s_ap_password) != AP_PASSWORD_LEN - 1) {
		s_ap_password[0] = '\0';
		return ESP_ERR_NVS_NOT_FOUND;
	}
	if (err == ESP_ERR_NVS_INVALID_LENGTH) {
		s_ap_password[0] = '\0';
		return ESP_ERR_NVS_NOT_FOUND;
	}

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
