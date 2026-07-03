#include "display.h"

#include "battery_icon.xbm"
#include "driver/i2c_master.h"
#include "droplet_icon.xbm"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "thermometer_icon.xbm"
#include "u8g2.h"
#include "wifi_icon.xbm"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TAG "display"

#define U8G2_I2C_MAX_BUFFER 1024

/* Fonts tuned for a 128x64 layout without overlap. */
#define FONT_LARGE  u8g2_font_inb21_mn
#define FONT_MEDIUM u8g2_font_helvB10_tf
#define FONT_SMALL  u8g2_font_6x12_tf

/* Horizontal offset for this SH1106 module: centres the 128 pixel
 * content in the controller's 132 column RAM.
 */
#define OLED_X_OFFSET 2

/* Status icon geometry. */
#define WIFI_ICON_X	 0
#define BATTERY_ICON_X	 (128 - battery_icon_width)
#define TOP_BAR_CENTRE_Y 8

/* Shared state defined here. */
sensor_data_t g_sensor_data;
SemaphoreHandle_t g_sensor_data_mutex;
TaskHandle_t g_display_task_handle;

/* u8g2 instance and OLED I²C device handle. */
static u8g2_t u8g2;
static i2c_master_dev_handle_t oled_dev_handle;

static uint8_t i2c_buffer[U8G2_I2C_MAX_BUFFER];
static uint16_t i2c_buffer_len;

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
static void sh1106_clear_extra_columns(void)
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
	    .scl_speed_hz = 100000,
	    .scl_wait_us = 0,
	};

	esp_err_t err =
	    i2c_master_bus_add_device(bus_handle, &dev_cfg, &oled_dev_handle);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to add OLED device: %s",
			 esp_err_to_name(err));
		return err;
	}

	/* The module is a 1.3" SH1106 panel. Use the Winstar variant which
	 * has a SH1106-specific init sequence (charge pump, DC-DC, VCOM).
	 */
	u8g2_Setup_sh1106_i2c_128x64_winstar_f(&u8g2, U8G2_R2, u8x8_byte_hw_i2c,
					       u8x8_gpio_and_delay);
	u8g2_InitDisplay(&u8g2);

	u8g2_SetPowerSave(&u8g2, 0);
	u8g2.u8x8.x_offset = OLED_X_OFFSET;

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

	return ESP_OK;
}

/* Draw the WiFi status icon. When not connected, overlay a cross. */
static void draw_wifi_icon(bool connected)
{
	u8g2_DrawXBM(&u8g2, WIFI_ICON_X, 0, wifi_icon_width, wifi_icon_height,
		     wifi_icon_bits);
	if (!connected) {
		uint8_t x0 = WIFI_ICON_X + 2;
		uint8_t y0 = 2;
		uint8_t x1 = WIFI_ICON_X + wifi_icon_width - 3;
		uint8_t y1 = wifi_icon_height - 3;

		u8g2_DrawLine(&u8g2, x0, y0, x1, y1);
		u8g2_DrawLine(&u8g2, x0, y1, x1, y0);
	}
}

/* Draw the battery icon. When charging, overlay a lightning bolt. */
static void draw_battery_icon(bool charging)
{
	u8g2_DrawXBM(&u8g2, BATTERY_ICON_X, 0, battery_icon_width,
		     battery_icon_height, battery_icon_bits);
	if (charging) {
		uint8_t bx = BATTERY_ICON_X + battery_icon_width / 2;

		u8g2_DrawLine(&u8g2, bx, 3, bx - 3, 8);
		u8g2_DrawLine(&u8g2, bx - 3, 8, bx + 1, 8);
		u8g2_DrawLine(&u8g2, bx + 1, 8, bx - 2, 13);
		u8g2_DrawLine(&u8g2, bx - 2, 13, bx + 3, 7);
		u8g2_DrawLine(&u8g2, bx + 3, 7, bx - 1, 7);
		u8g2_DrawLine(&u8g2, bx - 1, 7, bx, 3);
	}
}

static void draw_page_dots(u8g2_t *u8g2, uint8_t x, uint8_t y, uint8_t current,
			   uint8_t total)
{
	uint8_t radius = 2;
	uint8_t gap = 6;

	for (uint8_t i = 0; i < total; i++) {
		uint8_t cx = x + i * gap;
		if (i == current)
			u8g2_DrawDisc(u8g2, cx, y, radius, U8G2_DRAW_ALL);
		else
			u8g2_DrawCircle(u8g2, cx, y, radius, U8G2_DRAW_ALL);
	}
}

static void render_home_page(const sensor_data_t *data)
{
	char buf[32];

	u8g2_ClearBuffer(&u8g2);

	/* Top status bar: WiFi (left), page dots (centre), battery (right). */
	draw_wifi_icon(false);
	draw_battery_icon(true);
	draw_page_dots(&u8g2, 55, TOP_BAR_CENTRE_Y, 0, 4);

	/* CO2 label and unit, top-aligned. */
	u8g2_SetFont(&u8g2, FONT_SMALL);
	u8g2_DrawStr(&u8g2, 4, 28, "CO2");
	u8g2_uint_t ppm_w = u8g2_GetStrWidth(&u8g2, "ppm");
	u8g2_DrawStr(&u8g2, 124 - ppm_w, 28, "ppm");

	/* Large CO2 value, right-aligned next to ppm. */
	u8g2_SetFont(&u8g2, FONT_LARGE);
	if (data->ready) {
		snprintf(buf, sizeof(buf), "%u", data->co2_ppm);
	} else {
		snprintf(buf, sizeof(buf), "--");
	}
	u8g2_uint_t co2_w = u8g2_GetStrWidth(&u8g2, buf);
	int co2_x = 124 - (int)ppm_w - 6 - (int)co2_w;
	if (co2_x < 0)
		co2_x = 0;
	u8g2_DrawStr(&u8g2, co2_x, 40, buf);

	/* Temperature and humidity at the bottom. */
	u8g2_SetFont(&u8g2, FONT_MEDIUM);

	u8g2_DrawXBM(&u8g2, 4, 48, thermometer_icon_width,
		     thermometer_icon_height, thermometer_icon_bits);
	if (data->ready)
		snprintf(buf, sizeof(buf), "%.1f'C", data->temperature_c);
	else
		snprintf(buf, sizeof(buf), "--'C");
	u8g2_DrawStr(&u8g2, 18, 61, buf);

	if (data->ready)
		snprintf(buf, sizeof(buf), "%.0f%%", data->rh_pct);
	else
		snprintf(buf, sizeof(buf), "--%%");
	u8g2_uint_t rh_w = u8g2_GetStrWidth(&u8g2, buf);
	int droplet_x = 124 - (int)rh_w - 4 - (int)droplet_icon_width;
	if (droplet_x < 0)
		droplet_x = 0;
	u8g2_DrawXBM(&u8g2, droplet_x, 48, droplet_icon_width,
		     droplet_icon_height, droplet_icon_bits);
	u8g2_DrawStr(&u8g2, 124 - rh_w, 61, buf);

	u8g2_SendBuffer(&u8g2);
	sh1106_clear_extra_columns();
}

void display_task(void *pvParameters)
{
	(void)pvParameters;

	/* Render the home page immediately so something is visible even
	 * before the first sensor sample arrives.
	 */
	sensor_data_t local_copy;
	xSemaphoreTake(g_sensor_data_mutex, portMAX_DELAY);
	local_copy = g_sensor_data;
	xSemaphoreGive(g_sensor_data_mutex);
	render_home_page(&local_copy);

	while (1) {
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

		xSemaphoreTake(g_sensor_data_mutex, portMAX_DELAY);
		local_copy = g_sensor_data;
		xSemaphoreGive(g_sensor_data_mutex);

		render_home_page(&local_copy);
	}
}
