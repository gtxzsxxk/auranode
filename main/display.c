#include "display.h"

#include "battery_icon.xbm"
#include "driver/i2c_master.h"
#include "droplet_icon.xbm"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "face_excellent.xbm"
#include "face_fair.xbm"
#include "face_good.xbm"
#include "face_poor.xbm"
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

#define FONT_LARGE  u8g2_font_inb24_mn
#define FONT_MEDIUM u8g2_font_helvB12_tf
#define FONT_SMALL  u8g2_font_6x12_tf

static const unsigned char *face_bitmaps[] = {
    [AIR_EXCELLENT] = face_excellent_bits,
    [AIR_GOOD] = face_good_bits,
    [AIR_FAIR] = face_fair_bits,
    [AIR_POOR] = face_poor_bits,
};

static const char *quality_labels[] = {
    [AIR_EXCELLENT] = "EXCELLENT",
    [AIR_GOOD] = "GOOD",
    [AIR_FAIR] = "FAIR",
    [AIR_POOR] = "POOR",
};

/* Shared state defined here. */
sensor_data_t g_sensor_data;
SemaphoreHandle_t g_sensor_data_mutex;
TaskHandle_t g_display_task_handle;

/* u8g2 instance and OLED I²C device handle. */
static u8g2_t u8g2;
static i2c_master_dev_handle_t oled_dev_handle;

static uint8_t i2c_buffer[U8G2_I2C_MAX_BUFFER];
static uint16_t i2c_buffer_len;
static uint8_t i2c_dc_state;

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
		i2c_dc_state = 0;
		break;
	case U8X8_MSG_BYTE_SET_DC:
		i2c_dc_state = arg_int;
		break;
	case U8X8_MSG_BYTE_START_TRANSFER:
		i2c_buffer_len = 0;
		break;
	case U8X8_MSG_BYTE_END_TRANSFER: {
		uint8_t control_byte = (i2c_dc_state == 0) ? 0x00 : 0x40;
		uint8_t tx_buf[U8G2_I2C_MAX_BUFFER + 1];

		tx_buf[0] = control_byte;
		memcpy(&tx_buf[1], i2c_buffer, i2c_buffer_len);

		esp_err_t err = i2c_master_transmit(oled_dev_handle, tx_buf,
						    i2c_buffer_len + 1, 100);
		if (err != ESP_OK) {
			ESP_LOGE(TAG, "OLED I2C transmit failed: %s",
				 esp_err_to_name(err));
		}
		i2c_buffer_len = 0;
		break;
	}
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

esp_err_t display_init(i2c_master_bus_handle_t bus_handle)
{
	i2c_device_config_t dev_cfg = {
	    .dev_addr_length = I2C_ADDR_BIT_LEN_7,
	    .device_address = OLED_I2C_ADDR,
	    .scl_speed_hz = 400000,
	    .scl_wait_us = 0,
	};

	esp_err_t err =
	    i2c_master_bus_add_device(bus_handle, &dev_cfg, &oled_dev_handle);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to add OLED device: %s",
			 esp_err_to_name(err));
		return err;
	}

	u8g2_Setup_sh1106_i2c_128x64_noname_f(&u8g2, U8G2_R0, u8x8_byte_hw_i2c,
					      u8x8_gpio_and_delay);
	u8g2_InitDisplay(&u8g2);
	u8g2_SetPowerSave(&u8g2, 0);
	u8g2_ClearBuffer(&u8g2);
	u8g2_SendBuffer(&u8g2);

	g_sensor_data_mutex = xSemaphoreCreateMutex();
	if (g_sensor_data_mutex == NULL) {
		ESP_LOGE(TAG, "Failed to create sensor data mutex");
		return ESP_ERR_NO_MEM;
	}

	memset(&g_sensor_data, 0, sizeof(g_sensor_data));
	g_display_task_handle = NULL;

	return ESP_OK;
}

static air_quality_t evaluate_air_quality(uint16_t co2_ppm)
{
	static const uint16_t thresholds[] = {700, 1000, 1500};
	static const uint16_t hysteresis = 50;
	static air_quality_t current_quality = AIR_EXCELLENT;

	switch (current_quality) {
	case AIR_EXCELLENT:
		if (co2_ppm > thresholds[0] + hysteresis)
			current_quality = AIR_GOOD;
		break;
	case AIR_GOOD:
		if (co2_ppm > thresholds[1] + hysteresis)
			current_quality = AIR_FAIR;
		else if (co2_ppm < thresholds[0] - hysteresis)
			current_quality = AIR_EXCELLENT;
		break;
	case AIR_FAIR:
		if (co2_ppm > thresholds[2] + hysteresis)
			current_quality = AIR_POOR;
		else if (co2_ppm < thresholds[1] - hysteresis)
			current_quality = AIR_GOOD;
		break;
	case AIR_POOR:
		if (co2_ppm < thresholds[2] - hysteresis)
			current_quality = AIR_FAIR;
		break;
	}
	return current_quality;
}

static void draw_boxed_label(u8g2_t *u8g2, uint8_t x, uint8_t y,
			     const char *text)
{
	u8g2_uint_t w = u8g2_GetStrWidth(u8g2, text);
	u8g2_uint_t h = u8g2_GetAscent(u8g2) - u8g2_GetDescent(u8g2);
	uint8_t padding = 2;

	u8g2_DrawFrame(u8g2, x, y, w + padding * 2, h + padding * 2);
	u8g2_DrawStr(u8g2, x + padding, y + padding + u8g2_GetAscent(u8g2),
		     text);
}

static void draw_page_dots(u8g2_t *u8g2, uint8_t x, uint8_t y, uint8_t current,
			   uint8_t total)
{
	uint8_t radius = 3;
	uint8_t gap = 8;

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
	air_quality_t quality = evaluate_air_quality(data->co2_ppm);

	u8g2_ClearBuffer(&u8g2);

	/* Status icons. */
	u8g2_DrawXBM(&u8g2, 0, 0, wifi_icon_width, wifi_icon_height,
		     wifi_icon_bits);
	u8g2_DrawXBM(&u8g2, 128 - battery_icon_width, 0, battery_icon_width,
		     battery_icon_height, battery_icon_bits);

	/* CO2 label and value. */
	u8g2_SetFont(&u8g2, FONT_SMALL);
	u8g2_DrawStr(&u8g2, 0, 30, "CO2");

	u8g2_SetFont(&u8g2, FONT_LARGE);
	if (data->ready) {
		snprintf(buf, sizeof(buf), "%u", data->co2_ppm);
	} else {
		snprintf(buf, sizeof(buf), "--");
	}
	u8g2_DrawStr(&u8g2, 22, 38, buf);

	u8g2_SetFont(&u8g2, FONT_SMALL);
	u8g2_DrawStr(&u8g2, 108, 30, "ppm");

	/* Comfort box and face. */
	u8g2_SetFont(&u8g2, FONT_SMALL);
	draw_boxed_label(&u8g2, 72, 12, quality_labels[quality]);
	u8g2_DrawXBM(&u8g2, 80, 30, face_excellent_width, face_excellent_height,
		     face_bitmaps[quality]);

	/* Divider. */
	u8g2_DrawHLine(&u8g2, 0, 48, 128);

	/* Temperature and humidity. */
	u8g2_DrawXBM(&u8g2, 0, 50, thermometer_icon_width,
		     thermometer_icon_height, thermometer_icon_bits);
	u8g2_SetFont(&u8g2, FONT_MEDIUM);
	snprintf(buf, sizeof(buf), "%.1f'C", data->temperature_c);
	u8g2_DrawStr(&u8g2, 12, 63, buf);

	u8g2_DrawXBM(&u8g2, 70, 50, droplet_icon_width, droplet_icon_height,
		     droplet_icon_bits);
	snprintf(buf, sizeof(buf), "%.0f%%", data->rh_pct);
	u8g2_DrawStr(&u8g2, 82, 63, buf);

	/* Page dots: page 1 of 4. */
	draw_page_dots(&u8g2, 108, 60, 0, 4);

	u8g2_SendBuffer(&u8g2);
}

void display_task(void *pvParameters)
{
	(void)pvParameters;

	while (1) {
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

		sensor_data_t local_copy;
		xSemaphoreTake(g_sensor_data_mutex, portMAX_DELAY);
		local_copy = g_sensor_data;
		xSemaphoreGive(g_sensor_data_mutex);

		render_home_page(&local_copy);
	}
}
