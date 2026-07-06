#include "cert_manager.h"

#include "esp_log.h"
#include "string.h"

#define TAG "cert_manager"

static char s_cert_pem[2048];
static char s_key_pem[2048];

/* The device certificate and private key are generated at build time and
 * embedded into the app binary by main/CMakeLists.txt via
 * target_add_binary_data(... BINARY). They are unique per device image so
 * that factory reset does not erase the HTTPS credentials.
 */
extern const uint8_t
    device_cert_pem_start[] asm("_binary_device_cert_pem_start");
extern const uint8_t device_cert_pem_end[] asm("_binary_device_cert_pem_end");
extern const uint8_t device_key_pem_start[] asm("_binary_device_key_pem_start");
extern const uint8_t device_key_pem_end[] asm("_binary_device_key_pem_end");

static bool copy_embedded_pem(char *out, size_t out_len, const uint8_t *start,
			      const uint8_t *end)
{
	size_t len = (size_t)(end - start);

	if (len == 0 || len >= out_len) {
		ESP_LOGE(TAG, "Embedded PEM too large or empty (%zu bytes)",
			 len);
		return false;
	}

	memcpy(out, start, len);
	out[len] = '\0';
	return true;
}

esp_err_t cert_manager_init(void)
{
	if (!copy_embedded_pem(s_cert_pem, sizeof(s_cert_pem),
			       device_cert_pem_start, device_cert_pem_end)) {
		return ESP_FAIL;
	}

	if (!copy_embedded_pem(s_key_pem, sizeof(s_key_pem),
			       device_key_pem_start, device_key_pem_end)) {
		return ESP_FAIL;
	}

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
