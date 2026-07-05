#ifndef NVS_CONFIG_H
#define NVS_CONFIG_H

#include "esp_err.h"

#include <stdbool.h>
#include <stdint.h>

#define NVS_NAMESPACE "storage"

#define UPLINK_DEVICE_NAME_LEN 33
#define WIFI_SSID_LEN	       33
#define WIFI_PASS_LEN	       65
#define HOST_LEN	       64
#define TOPIC_LEN	       64
#define USER_LEN	       32
#define URL_LEN		       129
#define AP_PASSWORD_LEN	       13

typedef struct {
	/*
	 * User-configurable identifier used for the MQTT/ThingsBoard uplink.
	 * This is exposed to the user as "Uplink device name" and is used as
	 * the MQTT client ID. It must not be used for AP SSID, mDNS hostname,
	 * or any other device naming purpose.
	 */
	char uplink_device_name[UPLINK_DEVICE_NAME_LEN];
	char wifi_ssid[WIFI_SSID_LEN];
	char wifi_pass[WIFI_PASS_LEN];
	char uplink_mode[16];
	uint16_t uplink_interval_s;
	char mqtt_host[HOST_LEN];
	uint16_t mqtt_port;
	char mqtt_user[USER_LEN];
	char mqtt_pass[WIFI_PASS_LEN];
	char mqtt_topic[TOPIC_LEN];
	char http_url[URL_LEN];
	bool http_insecure;
	char ap_password[AP_PASSWORD_LEN];
} auranode_config_t;

esp_err_t nvs_config_init(void);

esp_err_t nvs_config_load(auranode_config_t *cfg);
esp_err_t nvs_config_save(const auranode_config_t *cfg);
void nvs_config_load_default(auranode_config_t *cfg);
void nvs_config_build_device_name(char *out, size_t len);

#endif /* NVS_CONFIG_H */
