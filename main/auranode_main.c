#include "cert_manager.h"
#include "config_manager.h"
#include "display.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lifecycle.h"
#include "nvs.h"
#include "nvs_config.h"
#include "scd41.h"
#include "sdkconfig.h"
#include "sensor_state.h"
#include "system_commands.h"
#include "uplink_task.h"
#include "web_server.h"
#include "wifi_manager.h"

#include <stdio.h>

#define TAG "auranode"

#define SCD41_SDA_GPIO 8
#define SCD41_SCL_GPIO 9

#define READER_STACK_SIZE 4096
#define READER_PRIORITY	  5

static TaskHandle_t s_reader_task_handle;

static void scd41_reader_task(void *pvParameters)
{
	i2c_master_dev_handle_t scd41_dev =
	    (i2c_master_dev_handle_t)pvParameters;
	int consecutive_failures = 0;

	/* Wait for SCD4x power-up (datasheet: up to 1000 ms). */
	vTaskDelay(pdMS_TO_TICKS(1000));

	/* Stop any periodic measurement that might already be running. */
	esp_err_t err = scd41_stop_periodic_measurement(scd41_dev);
	if (err != ESP_OK) {
		ESP_LOGW(
		    TAG,
		    "Stop periodic measurement failed or sensor was idle: %s",
		    esp_err_to_name(err));
	}

	err = scd41_start_periodic_measurement(scd41_dev);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to start periodic measurement: %s",
			 esp_err_to_name(err));
		sensor_state_set_fault(true);
		s_reader_task_handle = NULL;
		vTaskDelete(NULL);
	}

	/* First sample is available after ~5 seconds. */
	vTaskDelay(pdMS_TO_TICKS(5000));

	while (1) {
		bool ready = false;
		for (int retries = 0; retries < 50 && !ready; retries++) {
			err = scd41_get_data_ready_status(scd41_dev, &ready);
			if (err != ESP_OK) {
				ESP_LOGE(TAG, "Data ready status failed: %s",
					 esp_err_to_name(err));
				break;
			}
			if (!ready) {
				vTaskDelay(pdMS_TO_TICKS(100));
			}
		}

		if (ready) {
			uint16_t co2_ppm;
			float temperature_c;
			float rh_pct;
			err = scd41_read_measurement(scd41_dev, &co2_ppm,
						     &temperature_c, &rh_pct);
			if (err == ESP_OK) {
				consecutive_failures = 0;
				sensor_state_set_fault(false);

				printf("CO2: %u ppm, T: %.2f C, RH: %.2f %%\n",
				       co2_ppm, temperature_c, rh_pct);
				fflush(stdout);

				xSemaphoreTake(g_sensor_data_mutex,
					       portMAX_DELAY);
				g_sensor_data.co2_ppm = co2_ppm;
				g_sensor_data.temperature_c = temperature_c;
				g_sensor_data.rh_pct = rh_pct;
				g_sensor_data.ready = true;
				xSemaphoreGive(g_sensor_data_mutex);

				if (g_display_task_handle != NULL) {
					xTaskNotify(g_display_task_handle,
						    DISPLAY_NOTIFY_DATA,
						    eSetBits);
				}
			} else {
				ESP_LOGE(TAG, "Read measurement failed: %s",
					 esp_err_to_name(err));
				consecutive_failures++;
			}
		} else {
			ESP_LOGW(TAG, "Sensor data not ready");
			consecutive_failures++;
		}

		if (consecutive_failures >= 5 && !sensor_state_is_fault()) {
			sensor_state_set_fault(true);
			ESP_LOGE(TAG, "Sensor fault detected");
			if (g_display_task_handle != NULL) {
				xTaskNotify(g_display_task_handle,
					    DISPLAY_NOTIFY_DATA, eSetBits);
			}
		}

		vTaskDelay(pdMS_TO_TICKS(5000));
	}
}

void app_main(void)
{
	ESP_LOGI(TAG, "AuraNode starting");

	if (lifecycle_init() != ESP_OK) {
		ESP_LOGE(TAG, "Lifecycle init failed");
		return;
	}

	esp_err_t nvs_err = nvs_config_init();
	if (nvs_err != ESP_OK) {
		ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(nvs_err));
		goto fail_nvs;
	}
	if (sensor_state_init() != ESP_OK) {
		ESP_LOGE(TAG, "Sensor state init failed");
		goto fail_sensor;
	}
	if (system_commands_init() != ESP_OK) {
		ESP_LOGE(TAG, "System commands init failed");
		goto fail_system;
	}

	{
		esp_err_t ap_err = config_manager_load_ap_password();
		if (ap_err == ESP_OK && !config_manager_is_ap_password_set()) {
			ESP_ERROR_CHECK(config_manager_generate_ap_password());
		} else if (ap_err == ESP_ERR_NVS_NOT_FOUND) {
			ESP_LOGI(
			    TAG,
			    "AP password not found, generating new password");
			ESP_ERROR_CHECK(config_manager_generate_ap_password());
		} else if (ap_err != ESP_OK) {
			ESP_LOGE(TAG, "Failed to load AP password: %s",
				 esp_err_to_name(ap_err));
		}
	}

	i2c_master_bus_config_t i2c_mst_config = {
	    .i2c_port = I2C_NUM_0,
	    .sda_io_num = SCD41_SDA_GPIO,
	    .scl_io_num = SCD41_SCL_GPIO,
	    .clk_source = I2C_CLK_SRC_DEFAULT,
	    .glitch_ignore_cnt = 7,
	    .intr_priority = 0,
	    .trans_queue_depth = 0,
	    .flags =
		{
		    .enable_internal_pullup = true,
		},
	};

	i2c_master_bus_handle_t bus_handle = NULL;
	esp_err_t err = i2c_new_master_bus(&i2c_mst_config, &bus_handle);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to create I2C bus: %s",
			 esp_err_to_name(err));
		goto fail_i2c;
	}

	i2c_master_dev_handle_t scd41_dev;
	err = scd41_init(bus_handle, &scd41_dev);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to add SCD41 device: %s",
			 esp_err_to_name(err));
		goto fail_scd41;
	}

	err = display_init(bus_handle);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to init display: %s",
			 esp_err_to_name(err));
		goto fail_display_init;
	}

	err = cert_manager_init();
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to init cert manager: %s",
			 esp_err_to_name(err));
		goto fail_cert;
	}

	err = wifi_manager_init();
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to init WiFi manager: %s",
			 esp_err_to_name(err));
		goto fail_wifi;
	}

	err = web_server_start();
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to start web server: %s",
			 esp_err_to_name(err));
		goto fail_web;
	}

	BaseType_t display_task_created =
	    xTaskCreate(display_task, "display", DISPLAY_TASK_STACK_SIZE, NULL,
			DISPLAY_TASK_PRIORITY, &g_display_task_handle);
	if (display_task_created != pdPASS) {
		ESP_LOGE(TAG, "Failed to create display task");
		goto fail_display_task;
	}

	BaseType_t task_created =
	    xTaskCreate(scd41_reader_task, "scd41_reader", READER_STACK_SIZE,
			scd41_dev, READER_PRIORITY, &s_reader_task_handle);
	if (task_created != pdPASS) {
		ESP_LOGE(TAG, "Failed to create reader task");
		goto fail_reader;
	}

	{
		auranode_config_t cfg;

		err = nvs_config_load(&cfg);
		if (err != ESP_OK) {
			ESP_LOGW(TAG,
				 "Failed to load config: %s, using defaults",
				 esp_err_to_name(err));
			nvs_config_load_default(&cfg);
		}
		err = uplink_task_start(&cfg);
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "Failed to start uplink task: %s",
				 esp_err_to_name(err));
			goto fail_uplink;
		}
	}

	return;

fail_uplink:
	/* uplink_task_start cleans up its own resources on failure. */
	if (s_reader_task_handle != NULL) {
		vTaskDelete(s_reader_task_handle);
		s_reader_task_handle = NULL;
	}
fail_reader:
	if (g_display_task_handle != NULL) {
		vTaskDelete(g_display_task_handle);
		g_display_task_handle = NULL;
	}
fail_display_task:
	web_server_stop();
fail_web:
	esp_wifi_stop();
	esp_wifi_deinit();
fail_wifi:
	/* cert_manager loads const data; nothing to free */
fail_cert:
	/* display_init has no deinit; I2C device is released with bus */
fail_display_init:
	/* scd41_init has no deinit; I2C device is released with bus */
fail_scd41:
	if (bus_handle != NULL)
		i2c_del_master_bus(bus_handle);
fail_i2c:
	/* system_commands queue/task; nothing to free */
fail_system:
	/* sensor_state mutex and data; nothing to free */
fail_sensor:
	/* sensor_state mutex and data; nothing to free */
fail_nvs:
	/* nvs_config no dynamic resources */
	return;
}
