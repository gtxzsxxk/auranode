#include "mdns_manager.h"

#include "esp_log.h"
#include "mdns.h"

#define TAG "mdns"

static bool s_mdns_started;

esp_err_t mdns_manager_start(const char *hostname)
{
	if (s_mdns_started) {
		ESP_LOGI(TAG, "mDNS already running for %s.local", hostname);
		return ESP_OK;
	}

	esp_err_t err = mdns_init();
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "mdns_init failed: %s", esp_err_to_name(err));
		return err;
	}

	err = mdns_hostname_set(hostname);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "mdns_hostname_set failed: %s",
			 esp_err_to_name(err));
		goto fail;
	}

	err = mdns_instance_name_set("AuraNode");
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "mdns_instance_name_set failed: %s",
			 esp_err_to_name(err));
		goto fail;
	}

	err = mdns_service_add(NULL, "_https", "_tcp", 443, NULL, 0);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "mdns_service_add failed: %s",
			 esp_err_to_name(err));
		goto fail;
	}

	s_mdns_started = true;
	ESP_LOGI(TAG, "mDNS hostname: %s.local", hostname);
	return ESP_OK;

fail:
	mdns_free();
	return err;
}
