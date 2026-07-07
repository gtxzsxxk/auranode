#include "display_pages.h"

#include "battery_icon.xbm"
#include "config_manager.h"
#include "droplet_icon.xbm"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "nvs_config.h"
#include "string_utils.h"
#include "thermometer_icon.xbm"
#include "time_utils.h"
#include "u8g2.h"
#include "uplink_task.h"
#include "wifi_icon.xbm"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FONT_LARGE	 u8g2_font_inb21_mn
#define FONT_MEDIUM	 u8g2_font_helvB10_tf
#define FONT_SMALL	 u8g2_font_6x12_tf
#define FONT_BODY	 u8g2_font_6x10_tf
#define TOP_BAR_CENTRE_Y 8

#define OLED_WIDTH  128
#define BODY_MARGIN 4
#define MAX_LINE_BYTES                                         \
	(7 + WIFI_SSID_LEN + 1) /* longest prefix + SSID + NUL \
				 */

/* Body text baseline positions. Status bar is at y=0..12, so the first
 * body line starts well below it. Last line stays inside the 64 px canvas.
 */
#define BODY_LINE_1 26
#define BODY_LINE_2 35
#define BODY_LINE_3 44
#define BODY_LINE_4 53
#define BODY_LINE_5 62

extern u8g2_t u8g2;

static void draw_wifi_icon(bool connected)
{
	u8g2_DrawXBM(&u8g2, 0, 0, wifi_icon_width, wifi_icon_height,
		     wifi_icon_bits);
	if (!connected) {
		uint8_t x0 = 2;
		uint8_t y0 = 2;
		uint8_t x1 = wifi_icon_width - 3;
		uint8_t y1 = wifi_icon_height - 3;

		u8g2_DrawLine(&u8g2, x0, y0, x1, y1);
		u8g2_DrawLine(&u8g2, x0, y1, x1, y0);
	}
}

static void draw_battery_icon(bool charging)
{
	u8g2_DrawXBM(&u8g2, 128 - battery_icon_width, 0, battery_icon_width,
		     battery_icon_height, battery_icon_bits);
	if (charging) {
		uint8_t bx = 128 - battery_icon_width / 2;

		u8g2_DrawLine(&u8g2, bx, 3, bx - 3, 8);
		u8g2_DrawLine(&u8g2, bx - 3, 8, bx + 1, 8);
		u8g2_DrawLine(&u8g2, bx + 1, 8, bx - 2, 13);
		u8g2_DrawLine(&u8g2, bx - 2, 13, bx + 3, 7);
		u8g2_DrawLine(&u8g2, bx + 3, 7, bx - 1, 7);
		u8g2_DrawLine(&u8g2, bx - 1, 7, bx, 3);
	}
}

static void draw_page_dots(uint8_t x, uint8_t y, uint8_t current, uint8_t total)
{
	uint8_t radius = 2;
	uint8_t gap = 6;

	for (uint8_t i = 0; i < total; i++) {
		uint8_t cx = x + i * gap;
		if (i == current)
			u8g2_DrawDisc(&u8g2, cx, y, radius, U8G2_DRAW_ALL);
		else
			u8g2_DrawCircle(&u8g2, cx, y, radius, U8G2_DRAW_ALL);
	}
}

static void draw_status_bar(uint8_t page_index, bool sta_connected)
{
	draw_wifi_icon(sta_connected);
	draw_battery_icon(true);
	draw_page_dots(55, TOP_BAR_CENTRE_Y, page_index, 4);
}

static void draw_safe_label(const char *prefix, const char *value, uint8_t x,
			    uint8_t y, u8g2_uint_t max_width_px)
{
	char line[MAX_LINE_BYTES];
	char tmp[WIFI_SSID_LEN];

	if (value == NULL || value[0] == '\0') {
		snprintf(line, sizeof(line), "%sN/A", prefix);
	} else if (!string_is_basic_latin(value)) {
		snprintf(line, sizeof(line), "%s[non-ASCII]", prefix);
	} else {
		string_utf8_safe_copy(tmp, value, sizeof(tmp));
		snprintf(line, sizeof(line), "%s%s", prefix, tmp);
	}

	string_utf8_truncate_width(line, line, sizeof(line), &u8g2,
				   max_width_px);
	u8g2_DrawStr(&u8g2, x, y, line);
}

static void draw_centered_text(const char *str, uint8_t y)
{
	u8g2_uint_t w = u8g2_GetStrWidth(&u8g2, str);
	int x = (128 - (int)w) / 2;
	if (x < 0)
		x = 0;
	u8g2_DrawStr(&u8g2, (u8g2_uint_t)x, y, str);
}

display_page_t display_pages_next(lifecycle_phase_t phase,
				  display_page_t current)
{
	(void)phase;

	switch (current) {
	case PAGE_HOME:
		return PAGE_NETWORK;
	case PAGE_NETWORK:
		return PAGE_SETUP;
	case PAGE_SETUP:
		return PAGE_DATA_LINK;
	case PAGE_DATA_LINK:
	default:
		return PAGE_HOME;
	}
}

uint32_t display_pages_dwell_ms(lifecycle_phase_t phase, display_page_t current)
{
	if (phase == PHASE_BOOT_CONFIG) {
		return (current == PAGE_HOME) ? 5000 : 2500;
	}
	return (current == PAGE_HOME) ? 10000 : 2000;
}

static void render_home_page(const sensor_data_t *data)
{
	char buf[32];

	u8g2_SetFont(&u8g2, FONT_SMALL);
	u8g2_DrawStr(&u8g2, 4, 28, "CO2");
	u8g2_uint_t ppm_w = u8g2_GetStrWidth(&u8g2, "ppm");
	u8g2_DrawStr(&u8g2, 124 - ppm_w, 28, "ppm");

	u8g2_SetFont(&u8g2, FONT_LARGE);
	if (data->ready) {
		if (data->co2_ppm > 9999) {
			snprintf(buf, sizeof(buf), "9---");
		} else {
			snprintf(buf, sizeof(buf), "%u", data->co2_ppm);
		}
	} else {
		snprintf(buf, sizeof(buf), "--");
	}
	u8g2_uint_t co2_w = u8g2_GetStrWidth(&u8g2, buf);
	int co2_x = 124 - (int)ppm_w - 6 - (int)co2_w;
	if (co2_x < 0)
		co2_x = 0;
	u8g2_DrawStr(&u8g2, co2_x, 40, buf);

	u8g2_SetFont(&u8g2, FONT_MEDIUM);

	u8g2_DrawXBM(&u8g2, 4, 48, thermometer_icon_width,
		     thermometer_icon_height, thermometer_icon_bits);
	if (data->ready) {
		if (data->temperature_c < -99.9f) {
			snprintf(buf, sizeof(buf), "-9-.-'C");
		} else {
			snprintf(buf, sizeof(buf), "%.1f'C",
				 data->temperature_c);
		}
	} else {
		snprintf(buf, sizeof(buf), "--'C");
	}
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
}

static void render_network_page(const network_state_t *net)
{
	char line[MAX_LINE_BYTES];
	const char *mode;

	if (net->ap_active && net->sta_connected)
		mode = "APSTA";
	else if (net->ap_active)
		mode = "AP";
	else if (net->sta_connected)
		mode = "STA";
	else
		mode = "OFF";

	u8g2_SetFont(&u8g2, FONT_BODY);

	draw_centered_text("Network", BODY_LINE_1);

	snprintf(line, sizeof(line), "Mode: %s", mode);
	u8g2_DrawStr(&u8g2, 4, BODY_LINE_2, line);

	if (net->sta_connected) {
		draw_safe_label("STA: ", net->sta_ssid, 4, BODY_LINE_3,
				OLED_WIDTH - 2 * BODY_MARGIN);
		draw_safe_label("IP: ", net->sta_ip, 4, BODY_LINE_4,
				OLED_WIDTH - 2 * BODY_MARGIN);
		snprintf(line, sizeof(line), "RSSI: %d dBm", net->rssi);
		u8g2_DrawStr(&u8g2, 4, BODY_LINE_5, line);
	} else if (net->ap_active) {
		draw_safe_label("AP IP: ", "192.168.4.1", 4, BODY_LINE_3,
				OLED_WIDTH - 2 * BODY_MARGIN);
	} else {
		draw_safe_label("IP: ", NULL, 4, BODY_LINE_3,
				OLED_WIDTH - 2 * BODY_MARGIN);
	}
}

static void render_setup_page(lifecycle_phase_t phase,
			      const network_state_t *net)
{
	char line[MAX_LINE_BYTES];
	char hostname[WIFI_SSID_LEN + sizeof(".local")];
	const char *ap_ip = "192.168.4.1";

	(void)phase;

	u8g2_SetFont(&u8g2, FONT_BODY);

	draw_centered_text("Setup", BODY_LINE_1);

	if (net->sta_connected) {
		/* The AP password is also the web admin password; keep it
		 * visible after the device joins the user's Wi-Fi so the login
		 * page can be reached via the STA IP or mDNS hostname.
		 */
		snprintf(line, sizeof(line), "Pass: %s",
			 config_manager_get_ap_password());
		u8g2_DrawStr(&u8g2, 4, BODY_LINE_2, line);

		draw_safe_label("IP: ", net->sta_ip, 4, BODY_LINE_3,
				OLED_WIDTH - 2 * BODY_MARGIN);

		u8g2_DrawStr(&u8g2, 4, BODY_LINE_4, "https://");

		snprintf(hostname, sizeof(hostname), "%s.local", net->ap_ssid);
		string_utf8_safe_copy(line, hostname, sizeof(line));
		string_utf8_truncate_width(line, line, sizeof(line), &u8g2,
					   OLED_WIDTH - 2 * BODY_MARGIN);
		u8g2_DrawStr(&u8g2, 4, BODY_LINE_5, line);
	} else if (net->ap_active) {
		draw_safe_label("WiFi: ", net->ap_ssid, 4, BODY_LINE_2,
				OLED_WIDTH - 2 * BODY_MARGIN);

		snprintf(line, sizeof(line), "Pass: %s",
			 config_manager_get_ap_password());
		u8g2_DrawStr(&u8g2, 4, BODY_LINE_3, line);

		draw_safe_label("IP: ", ap_ip, 4, BODY_LINE_4,
				OLED_WIDTH - 2 * BODY_MARGIN);

		u8g2_DrawStr(&u8g2, 4, BODY_LINE_5, "https://192.168.4.1");
	} else {
		u8g2_DrawStr(&u8g2, 4, BODY_LINE_2, "Not connected");
		u8g2_DrawStr(&u8g2, 4, BODY_LINE_3, "Power cycle");
		u8g2_DrawStr(&u8g2, 4, BODY_LINE_4, "to enter setup mode");
	}
}

static void render_data_link_page(void)
{
	uplink_public_state_t state = uplink_get_state();
	const char *state_str;
	char line[40];
	int64_t now_ms = time_ms();
	int64_t elapsed_ms =
	    state.last_success_ms > 0 ? now_ms - state.last_success_ms : 0;

	switch (state.state) {
	case UPLINK_STATE_OFF:
		state_str = "Off";
		break;
	case UPLINK_STATE_DISCONNECTED:
		state_str = "Disconnected";
		break;
	case UPLINK_STATE_CONNECTING:
		state_str = "Connecting";
		break;
	case UPLINK_STATE_CONNECTED:
		state_str = "Connected";
		break;
	default:
		state_str = "Unknown";
		break;
	}

	u8g2_SetFont(&u8g2, FONT_BODY);

	draw_centered_text("Data Link", BODY_LINE_1);

	snprintf(line, sizeof(line), "Mode: %s", state.mode);
	string_utf8_truncate_width(line, line, sizeof(line), &u8g2,
				   OLED_WIDTH - 2 * BODY_MARGIN);
	u8g2_DrawStr(&u8g2, 4, BODY_LINE_2, line);

	snprintf(line, sizeof(line), "State: %s", state_str);
	u8g2_DrawStr(&u8g2, 4, BODY_LINE_3, line);

	if (state.last_error_category != UPLINK_ERR_NONE) {
		/* Show the specific failure reason; internal state stays broad.
		 */
		strlcpy(line, state.last_error_text, sizeof(line));
		string_utf8_truncate_width(line, line, sizeof(line), &u8g2,
					   OLED_WIDTH - 2 * BODY_MARGIN);
	} else if (state.last_success_ms > 0) {
		int64_t elapsed_s = elapsed_ms / 1000;

		if (elapsed_s > 999) {
			snprintf(line, sizeof(line), "Last: 9-- s ago");
		} else {
			snprintf(line, sizeof(line), "Last: %lld s ago",
				 (long long)elapsed_s);
		}
	} else {
		snprintf(line, sizeof(line), "Last: --");
	}
	u8g2_DrawStr(&u8g2, 4, BODY_LINE_4, line);

	snprintf(line, sizeof(line), "Interval: %lu s",
		 (unsigned long)state.interval_s);
	u8g2_DrawStr(&u8g2, 4, BODY_LINE_5, line);
}

static void render_sensor_error_page(void)
{
	u8g2_SetFont(&u8g2, FONT_MEDIUM);
	draw_centered_text("SENSOR ERROR", 28);
	u8g2_SetFont(&u8g2, FONT_SMALL);
	draw_centered_text("Check SCD41 wiring", 40);
}

void display_pages_render(display_page_t page, lifecycle_phase_t phase,
			  const sensor_data_t *sensor, network_state_t *net)
{
	(void)phase;

	u8g2_ClearBuffer(&u8g2);

	if (sensor_state_is_fault()) {
		net->rssi = wifi_manager_get_rssi();
		draw_status_bar((uint8_t)page, net->sta_connected);
		render_sensor_error_page();
		u8g2_SendBuffer(&u8g2);
		return;
	}

	net->rssi = wifi_manager_get_rssi();
	draw_status_bar((uint8_t)page, net->sta_connected);

	switch (page) {
	case PAGE_HOME:
		render_home_page(sensor);
		break;
	case PAGE_NETWORK:
		render_network_page(net);
		break;
	case PAGE_SETUP:
		render_setup_page(phase, net);
		break;
	case PAGE_DATA_LINK:
		render_data_link_page();
		break;
	default:
		break;
	}

	u8g2_SendBuffer(&u8g2);
}
