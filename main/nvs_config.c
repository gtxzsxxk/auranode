#include "nvs_config.h"

#include "esp_efuse.h"
#include "esp_log.h"
#include "esp_mac.h"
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
		if (out != fallback)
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

/*
 * Build the canonical, hardware-derived device identifier:
 * auranode-XXXX where XXXX is the last two bytes of the factory MAC
 * address. This identifier is the single source of truth for the AP
 * SSID, mDNS hostname, setup page, and any other place that needs a
 * stable device name. It is intentionally separate from the user-config
 * uplink_device_name field, which is used only as the MQTT/ThingsBoard
 * uplink client identifier.
 */
void nvs_config_build_device_name(char *out, size_t len)
{
	uint8_t mac[6];

	ESP_ERROR_CHECK(esp_efuse_mac_get_default(mac));
	snprintf(out, len, "auranode-%02X%02X", mac[4], mac[5]);
}

void nvs_config_load_default(auranode_config_t *cfg)
{
	memset(cfg, 0, sizeof(*cfg));
	/*
	 * Default uplink device name matches the hardware-derived AP SSID.
	 * Users may change it later; it still only affects the uplink client
	 * ID, never the AP SSID or mDNS hostname.
	 */
	nvs_config_build_device_name(cfg->uplink_device_name,
				     sizeof(cfg->uplink_device_name));
	strlcpy(cfg->uplink_mode, "none", sizeof(cfg->uplink_mode));
	cfg->uplink_interval_s = 30;
	cfg->mqtt_port = 1883;
}

#ifdef CONFIG_NVS_SEC_KEY_PROTECT_NONE
/*
 * Development builds set CONFIG_NVS_SEC_KEY_PROTECT_NONE, which tells the
 * nvs_sec_provider component not to register any default scheme.  Without a
 * registered scheme, nvs_flash_init() cannot initialize encrypted NVS.  We
 * therefore register a minimal custom scheme here that derives per-device
 * encryption/tweak keys from the factory MAC address.  This keeps NVS data
 * encrypted on flash while avoiding any dependency on eFuse HMAC or flash
 * encryption, and it does not require a separate nvs_keys partition.
 */
#define AURANODE_NVS_SCHEME_ID 2

static void derive_nvs_keys_from_mac(uint8_t *eky, uint8_t *tky)
{
	uint8_t mac[6];

	ESP_ERROR_CHECK(esp_efuse_mac_get_default(mac));
	for (int i = 0; i < NVS_KEY_SIZE; i++) {
		eky[i] = mac[i % 6] ^ (uint8_t)(i * 7) ^ 0xA5U;
		tky[i] = mac[i % 6] ^ (uint8_t)(i * 13) ^ 0x5AU;
	}
}

static esp_err_t auranode_nvs_read_cfg(const void *scheme_data,
				       nvs_sec_cfg_t *cfg)
{
	(void)scheme_data;

	if (cfg == NULL)
		return ESP_ERR_INVALID_ARG;

	derive_nvs_keys_from_mac(cfg->eky, cfg->tky);
	return ESP_OK;
}

static esp_err_t auranode_nvs_gen_keys(const void *scheme_data,
				       nvs_sec_cfg_t *cfg)
{
	return auranode_nvs_read_cfg(scheme_data, cfg);
}
#endif

esp_err_t nvs_config_init(void)
{
	esp_err_t err;

#ifdef CONFIG_NVS_SEC_KEY_PROTECT_NONE
	nvs_sec_scheme_t scheme = {
	    .scheme_id = AURANODE_NVS_SCHEME_ID,
	    .scheme_data = NULL,
	    .nvs_flash_key_gen = auranode_nvs_gen_keys,
	    .nvs_flash_read_cfg = auranode_nvs_read_cfg,
	};

	err = nvs_flash_register_security_scheme(&scheme);
	if (err != ESP_OK) {
		ESP_LOGE(TAG,
			 "Failed to register custom NVS security scheme: %s",
			 esp_err_to_name(err));
		return err;
	}
#endif

	/*
	 * nvs_flash_init() handles both plain and encrypted NVS automatically
	 * based on CONFIG_NVS_ENCRYPTION and the configured key-protection
	 * scheme.
	 */
	err = nvs_flash_init();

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

	/*
	 * Start with an empty uplink device name so missing keys are
	 * detectable. nvs_config_load_default() pre-fills a default, but we
	 * want to try the new key, then the legacy key, before falling back.
	 */
	cfg->uplink_device_name[0] = '\0';

	err =
	    load_str(handle, "uplink_dev_name", cfg->uplink_device_name,
		     sizeof(cfg->uplink_device_name), cfg->uplink_device_name);
	if (err != ESP_OK)
		goto out;

	/*
	 * Backward compatibility: older firmware stored the uplink device
	 * name under the key "device_name". If the new key is missing but
	 * the old key exists, migrate the value in place.
	 */
	if (cfg->uplink_device_name[0] == '\0') {
		err = load_str(handle, "device_name", cfg->uplink_device_name,
			       sizeof(cfg->uplink_device_name),
			       cfg->uplink_device_name);
		if (err != ESP_OK)
			goto out;

		if (cfg->uplink_device_name[0] != '\0') {
			nvs_handle_t write_handle;
			esp_err_t migration_err;

			ESP_LOGW(TAG,
				 "Migrating device_name to uplink_dev_name");
			migration_err = nvs_open(NVS_NAMESPACE, NVS_READWRITE,
						 &write_handle);
			if (migration_err != ESP_OK) {
				ESP_LOGE(
				    TAG,
				    "Failed to open writable NVS handle: %s",
				    esp_err_to_name(migration_err));
				goto migration_done;
			}

			migration_err =
			    nvs_set_str(write_handle, "uplink_dev_name",
					cfg->uplink_device_name);
			if (migration_err != ESP_OK) {
				ESP_LOGE(TAG,
					 "Failed to write migrated "
					 "uplink_dev_name: %s",
					 esp_err_to_name(migration_err));
				nvs_close(write_handle);
				goto migration_done;
			}

			migration_err = nvs_commit(write_handle);
			if (migration_err != ESP_OK) {
				ESP_LOGE(TAG,
					 "Failed to commit migrated "
					 "uplink_dev_name: %s",
					 esp_err_to_name(migration_err));
				nvs_close(write_handle);
				goto migration_done;
			}

			nvs_close(write_handle);
		}

	migration_done:;
	}

	if (cfg->uplink_device_name[0] == '\0') {
		nvs_config_build_device_name(cfg->uplink_device_name,
					     sizeof(cfg->uplink_device_name));
	}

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
	if (err != ESP_OK)
		goto out;

	err = load_str(handle, "http_url", cfg->http_url, sizeof(cfg->http_url),
		       cfg->http_url);
	if (err != ESP_OK)
		goto out;

	uint8_t http_insec = cfg->http_insecure ? 1 : 0;
	err = nvs_get_u8(handle, "http_insec", &http_insec);
	if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
		goto out;
	cfg->http_insecure = http_insec != 0;

	err = load_str(handle, "ap_password", cfg->ap_password,
		       sizeof(cfg->ap_password), cfg->ap_password);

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

	err = nvs_set_str(handle, "uplink_dev_name", cfg->uplink_device_name);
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
	err = nvs_set_str(handle, "http_url", cfg->http_url);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_u8(handle, "http_insec", cfg->http_insecure ? 1 : 0);
	if (err != ESP_OK)
		goto out;
	err = nvs_set_str(handle, "ap_password", cfg->ap_password);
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
