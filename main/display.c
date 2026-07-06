#include "display.h"

#include "display_pages.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lifecycle.h"
#include "u8g2.h"
#include "wifi_manager.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TAG "display"

#define U8G2_I2C_MAX_BUFFER 1024

/* u8g2 instance is shared with display_pages.c */
u8g2_t u8g2;

static i2c_master_dev_handle_t oled_dev_handle;

static uint8_t i2c_buffer[U8G2_I2C_MAX_BUFFER];
static uint16_t i2c_buffer_len;

/* Shared state defined here. */
sensor_data_t g_sensor_data;
SemaphoreHandle_t g_sensor_data_mutex;
TaskHandle_t g_display_task_handle;
volatile bool g_sensor_fault;

static uint8_t u8x8_byte_hw_i2c(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int,
				void *arg_ptr)
{
	uint8_t *data;

	(void)u8x8;

	switch (msg) {
	case U8X8_MSG_BYTE_SEND:
		data = (uint8_t *)arg_ptr;
		while (arg_int > 0) {
			if (i2c_buffer_len < U8G2_I2C_MAX_BUFFER) {
				i2c_buffer[i2c_buffer_len++] = *data;
			}
			data++;
			arg_int--;
		}
		break;
	case U8X8_MSG_BYTE_INIT:
		i2c_buffer_len = 0;
		break;
	case U8X8_MSG_BYTE_SET_DC:
		/* I2C CAD layer sends the control byte (0x00/0x40) itself,
		 * so nothing to do here.
		 */
		break;
	case U8X8_MSG_BYTE_START_TRANSFER:
		i2c_buffer_len = 0;
		break;
	case U8X8_MSG_BYTE_END_TRANSFER:
		if (i2c_buffer_len == 0)
			break;

		esp_err_t err = i2c_master_transmit(oled_dev_handle, i2c_buffer,
						    i2c_buffer_len, 100);
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "OLED I2C transmit failed: %s",
				 esp_err_to_name(err));
		}
		i2c_buffer_len = 0;
		break;
	default:
		return 0;
	}
	return 1;
}

static uint8_t u8x8_gpio_and_delay(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int,
				   void *arg_ptr)
{
	(void)u8x8;
	(void)arg_ptr;

	switch (msg) {
	case U8X8_MSG_GPIO_AND_DELAY_INIT:
		break;
	case U8X8_MSG_DELAY_MILLI:
		vTaskDelay(pdMS_TO_TICKS(arg_int));
		break;
	case U8X8_MSG_DELAY_10MICRO:
		esp_rom_delay_us(arg_int * 10);
		break;
	case U8X8_MSG_DELAY_100NANO:
		break;
	default:
		break;
	}
	return 1;
}

/* SH1106 has 132 RAM columns but the panel is 128 px wide. When the
 * panel shows all 132 columns, the 4 extra columns (128-131) contain
 * random power-up data and appear as garbage on the right edge. This
 * function clears those columns after each frame.
 */
void sh1106_clear_extra_columns(void)
{
	for (uint8_t page = 0; page < 8; page++) {
		uint8_t cmd_buf[4] = {
		    0x00,
		    (uint8_t)(0xb0 | page),
		    0x00,
		    0x18,
		};
		uint8_t data_buf[5] = {0x40, 0x00, 0x00, 0x00, 0x00};

		esp_err_t err = i2c_master_transmit(oled_dev_handle, cmd_buf,
						    sizeof(cmd_buf), 100);
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "Extra column cmd failed: %s",
				 esp_err_to_name(err));
			return;
		}

		err = i2c_master_transmit(oled_dev_handle, data_buf,
					  sizeof(data_buf), 100);
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "Extra column data failed: %s",
				 esp_err_to_name(err));
			return;
		}
	}
}

static bool probe_i2c_address(i2c_master_bus_handle_t bus_handle,
			      uint8_t addr_7bit)
{
	i2c_device_config_t dev_cfg = {
	    .dev_addr_length = I2C_ADDR_BIT_LEN_7,
	    .device_address = addr_7bit,
	    .scl_speed_hz = 100000,
	    .scl_wait_us = 0,
	};
	i2c_master_dev_handle_t probe_handle;

	esp_err_t err =
	    i2c_master_bus_add_device(bus_handle, &dev_cfg, &probe_handle);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to add probe device 0x%02X: %s",
			 addr_7bit, esp_err_to_name(err));
		return false;
	}

	uint8_t dummy = 0;
	err = i2c_master_transmit(probe_handle, &dummy, 1, 50);
	i2c_master_bus_rm_device(probe_handle);

	if (err == ESP_OK) {
		ESP_LOGI(TAG, "I2C device detected at 0x%02X", addr_7bit);
		return true;
	}
	return false;
}

esp_err_t display_init(i2c_master_bus_handle_t bus_handle)
{
	bool found_3c = probe_i2c_address(bus_handle, 0x3C);
	bool found_3d = probe_i2c_address(bus_handle, 0x3D);

	uint8_t selected_addr = OLED_I2C_ADDR;
	if (!found_3c && found_3d) {
		selected_addr = 0x3D;
	} else if (found_3c && found_3d) {
		ESP_LOGW(TAG, "Both 0x3C and 0x3D responded; using 0x3C");
	} else if (!found_3c && !found_3d) {
		ESP_LOGE(TAG, "No OLED detected at 0x3C or 0x3D");
		return ESP_ERR_NOT_FOUND;
	}

	i2c_device_config_t dev_cfg = {
	    .dev_addr_length = I2C_ADDR_BIT_LEN_7,
	    .device_address = selected_addr,
	    .scl_speed_hz = 1000000,
	    .scl_wait_us = 0,
	};

	esp_err_t err =
	    i2c_master_bus_add_device(bus_handle, &dev_cfg, &oled_dev_handle);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to add OLED device: %s",
			 esp_err_to_name(err));
		return err;
	}

	u8g2_Setup_sh1106_i2c_128x64_winstar_f(&u8g2, U8G2_R2, u8x8_byte_hw_i2c,
					       u8x8_gpio_and_delay);
	u8g2_InitDisplay(&u8g2);

	u8g2_SetPowerSave(&u8g2, 0);
	u8g2.u8x8.x_offset = 2;

	u8g2_ClearBuffer(&u8g2);
	u8g2_SendBuffer(&u8g2);
	sh1106_clear_extra_columns();

	g_sensor_data_mutex = xSemaphoreCreateMutex();
	if (g_sensor_data_mutex == NULL) {
		ESP_LOGE(TAG, "Failed to create sensor data mutex");
		i2c_master_bus_rm_device(oled_dev_handle);
		oled_dev_handle = NULL;
		return ESP_ERR_NO_MEM;
	}

	memset(&g_sensor_data, 0, sizeof(g_sensor_data));
	g_display_task_handle = NULL;
	g_sensor_fault = false;

	return ESP_OK;
}

void display_task(void *pvParameters)
{
	(void)pvParameters;

	display_page_t page = PAGE_HOME;
	lifecycle_phase_t phase = lifecycle_get_phase();
	sensor_data_t sensor;
	network_state_t net;

	xSemaphoreTake(g_sensor_data_mutex, portMAX_DELAY);
	sensor = g_sensor_data;
	xSemaphoreGive(g_sensor_data_mutex);

	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	net = g_network_state;
	xSemaphoreGive(g_network_state_mutex);

	display_pages_render(page, phase, &sensor, &net);
	sh1106_clear_extra_columns();

	TickType_t next_switch =
	    xTaskGetTickCount() +
	    pdMS_TO_TICKS(display_pages_dwell_ms(phase, page));

	while (1) {
		TickType_t now = xTaskGetTickCount();
		TickType_t timeout = 0;
		if (next_switch > now)
			timeout = next_switch - now;

		uint32_t notify_bits = 0;
		BaseType_t notified =
		    xTaskNotifyWait(0, ULONG_MAX, &notify_bits, timeout);

		if (notified == pdTRUE &&
		    (notify_bits & DISPLAY_NOTIFY_PHASE)) {
			phase = lifecycle_get_phase();
			page = PAGE_HOME;
			next_switch =
			    xTaskGetTickCount() +
			    pdMS_TO_TICKS(display_pages_dwell_ms(phase, page));
		} else if (notified == pdFALSE) {
			page = display_pages_next(phase, page);
			next_switch =
			    xTaskGetTickCount() +
			    pdMS_TO_TICKS(display_pages_dwell_ms(phase, page));
		}
		/* DATA notification falls through: just re-render
		 * the current page without touching the switch timer.
		 */

		xSemaphoreTake(g_sensor_data_mutex, portMAX_DELAY);
		sensor = g_sensor_data;
		xSemaphoreGive(g_sensor_data_mutex);

		xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
		net = g_network_state;
		xSemaphoreGive(g_network_state_mutex);

		display_pages_render(page, phase, &sensor, &net);
		sh1106_clear_extra_columns();
	}
}
