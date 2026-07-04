# OLED Carousel, AP/STA Exit, and String Safety Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement unified four-page OLED carousel, explicit AP/STA exit conditions, safe UTF-8 handling on OLED, and source-level string length validation.

**Architecture:** A new `string_utils` module provides UTF-8-safe copy/truncate helpers. `display_pages` switches to a single four-page carousel with phase-dependent dwell times and uses the new helpers for all dynamic text. `wifi_manager` exposes stop functions called from `lifecycle` at timeout/phase-transition and from the STA-GOT-IP handler. `web_server` validates field lengths before writing to NVS.

**Tech Stack:** ESP-IDF v6.0.2, C11, FreeRTOS, u8g2 (nixy4/u8g2 v0.1.4), ESP-IDF Wi-Fi/HTTP server APIs.

## Global Constraints

- Target chip: ESP32-C3 (RISC-V, single-core).
- Build with ESP-IDF v6.0.2; activate via `source ~/.espressif/tools/activate_idf_v6.0.2.sh`.
- MINIMAL_BUILD is ON; add any new `main/*.c` to `main/CMakeLists.txt`.
- Code style: Linux Kernel Coding Style, enforced by `clang-format` pre-commit hook.
- All user-facing replies from this agent must be plain text.

---

## File Structure

| File | Responsibility |
|------|----------------|
| `main/string_utils.h` | Declares UTF-8 safe copy/truncate helpers. |
| `main/string_utils.c` | Implements UTF-8 safe copy/truncate helpers. |
| `main/display_pages.h` | Page enum, render/next/dwell prototypes. |
| `main/display_pages.c` | Page renderers, carousel logic, OLED text safety. |
| `main/display.c` | Display task loop; calls `display_pages_dwell_ms`. |
| `main/wifi_manager.h` | Network state struct, init/RSSI, new stop/query APIs. |
| `main/wifi_manager.c` | Wi-Fi event handling, AP/STA stop implementations. |
| `main/lifecycle.h` | Phase enum and lifecycle APIs. |
| `main/lifecycle.c` | 3-minute timer and phase transitions; triggers radio shutdown. |
| `main/web_server.c` | HTTP handlers; adds field length validation. |
| `main/CMakeLists.txt` | Lists `main` component source files. |

---

## Task 1: Create `string_utils` module

**Files:**
- Create: `main/string_utils.h`
- Create: `main/string_utils.c`
- Modify: `main/CMakeLists.txt`
- Test: host-compile unit or ESP-IDF component build

**Interfaces:**
- Consumes: `u8g2.h` for `u8g2_t`, `u8g2_GetStrWidth`.
- Produces:
  - `void string_utf8_truncate_bytes(char *out, const char *in, size_t max_bytes);`
  - `void string_utf8_truncate_width(char *out, const char *in, size_t dest_size, u8g2_t *u8g2, u8g2_uint_t max_width_px);`
  - `bool string_is_basic_latin(const char *in);`
  - `void string_utf8_safe_copy(char *out, const char *in, size_t dest_size);`

- [ ] **Step 1: Write header `main/string_utils.h`**

```c
#ifndef STRING_UTILS_H
#define STRING_UTILS_H

#include "u8g2.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void string_utf8_truncate_bytes(char *out, const char *in, size_t max_bytes);
void string_utf8_truncate_width(char *out, const char *in, size_t dest_size,
                                u8g2_t *u8g2, u8g2_uint_t max_width_px);
bool string_is_basic_latin(const char *in);
void string_utf8_safe_copy(char *out, const char *in, size_t dest_size);

#endif /* STRING_UTILS_H */
```

- [ ] **Step 2: Implement `main/string_utils.c`**

```c
#include "string_utils.h"

#include <string.h>

void string_utf8_safe_copy(char *out, const char *in, size_t dest_size)
{
	string_utf8_truncate_bytes(out, in, dest_size > 0 ? dest_size - 1 : 0);
}

void string_utf8_truncate_bytes(char *out, const char *in, size_t max_bytes)
{
	if (max_bytes == 0 || out == NULL)
		return;

	size_t len = strlen(in);
	if (len > max_bytes)
		len = max_bytes;

	/* Walk back to a valid UTF-8 starting byte. */
	while (len > 0 && (in[len] & 0xC0) == 0x80)
		len--;

	memcpy(out, in, len);
	out[len] = '\0';
}

bool string_is_basic_latin(const char *in)
{
	for (size_t i = 0; in[i] != '\0'; i++) {
		if ((unsigned char)in[i] > 0x7F)
			return false;
	}
	return true;
}

void string_utf8_truncate_width(char *out, const char *in, size_t dest_size,
                                u8g2_t *u8g2, u8g2_uint_t max_width_px)
{
	if (dest_size == 0 || out == NULL)
		return;

	string_utf8_safe_copy(out, in, dest_size);

	if (u8g2 == NULL)
		return;

	/* u8g2_GetStrWidth handles UTF-8 byte strings. */
	while (out[0] != '\0' &&
	       u8g2_GetStrWidth(u8g2, out) > max_width_px) {
		string_utf8_truncate_bytes(out, out, strlen(out) - 1);
	}
}
```

- [ ] **Step 3: Add `string_utils.c` to `main/CMakeLists.txt`**

Append `string_utils.c` to the `SRCS` list:

```cmake
set(SRCS
    "auranode_main.c"
    "scd41.c"
    "display.c"
    "display_pages.c"
    "lifecycle.c"
    "wifi_manager.c"
    "mdns_manager.c"
    "nvs_config.c"
    "system_commands.c"
    "web_server.c"
    "uplink_task.c"
    "string_utils.c"
)
```

- [ ] **Step 4: Build to confirm new module compiles**

Run:
```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py set-target esp32c3
idf.py build
```
Expected: build succeeds.

- [ ] **Step 5: Commit**

```bash
git add main/string_utils.h main/string_utils.c main/CMakeLists.txt
git commit -m "feat(string_utils): add UTF-8 safe copy and truncate helpers

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

## Task 2: Unify four-page carousel and update dwell times

**Files:**
- Modify: `main/display_pages.c`
- Modify: `main/display_pages.h` (if needed)
- Test: build + runtime observation of page switching

**Interfaces:**
- Consumes: `lifecycle_phase_t` enum values.
- Produces: `display_page_t display_pages_next(lifecycle_phase_t phase, display_page_t current);` now ignores `phase`.
- Produces: `uint32_t display_pages_dwell_ms(lifecycle_phase_t phase, display_page_t current);` with updated timings.

- [ ] **Step 1: Update `display_pages_next` in `main/display_pages.c`**

Replace the existing function body with a single switch:

```c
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
```

- [ ] **Step 2: Update `display_pages_dwell_ms` in `main/display_pages.c`**

```c
uint32_t display_pages_dwell_ms(lifecycle_phase_t phase,
                                display_page_t current)
{
	if (phase == PHASE_BOOT_CONFIG) {
		return (current == PAGE_HOME) ? 5000 : 2500;
	}
	return (current == PAGE_HOME) ? 10000 : 2000;
}
```

- [ ] **Step 3: Build and verify no warnings**

```bash
idf.py build
```

- [ ] **Step 4: Commit**

```bash
git add main/display_pages.c
git commit -m "feat(display): unify four-page carousel and update dwell times

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

## Task 3: Fix display buffer sizes and UTF-8 safe rendering

**Files:**
- Modify: `main/display_pages.c`
- Modify: `main/display_pages.h` (add constants if useful)
- Test: build + OLED visual check with long/Chinese SSID

**Interfaces:**
- Consumes: `string_utils.h` helpers.
- Consumes: `WIFI_SSID_LEN` from `nvs_config.h`.
- Produces: a new static helper `draw_safe_label` for prefix + UTF-8 field.

- [ ] **Step 1: Include `string_utils.h` and define constants in `main/display_pages.c`**

At the top, add:

```c
#include "nvs_config.h"
#include "string_utils.h"
```

Define a display-safe body width constant near the font defines:

```c
#define OLED_WIDTH 128
#define BODY_MARGIN 4
#define MAX_LINE_BYTES (7 + WIFI_SSID_LEN + 1) /* "AP IP: " + SSID + NUL */
```

- [ ] **Step 2: Replace the old `truncate` helper with safe helpers**

Remove the entire `truncate()` function (lines ~85-98).

Add a new helper:

```c
static void draw_safe_label(const char *prefix, const char *value,
                            uint8_t x, uint8_t y,
                            u8g2_uint_t max_width_px)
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

	string_utf8_truncate_width(line, line, sizeof(line), &u8g2, max_width_px);
	u8g2_DrawStr(&u8g2, x, y, line);
}
```

- [ ] **Step 3: Update `render_network_page`**

Replace the label-drawing section with:

```c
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

	draw_safe_label("AP: ", net->ap_ssid, 4, BODY_LINE_3,
                        OLED_WIDTH - 2 * BODY_MARGIN);
	draw_safe_label("STA: ", net->sta_ssid, 4, BODY_LINE_4,
                        OLED_WIDTH - 2 * BODY_MARGIN);

	if (net->sta_connected) {
		snprintf(line, sizeof(line), "%s  %d dBm", net->sta_ip,
			 net->rssi);
	} else if (net->ap_active) {
		snprintf(line, sizeof(line), "AP IP: %s",
			 net->sta_ip[0] != '\0' ? net->sta_ip : "192.168.4.1");
	} else {
		snprintf(line, sizeof(line), "IP: N/A");
	}
	string_utf8_truncate_width(line, line, sizeof(line), &u8g2,
                                   OLED_WIDTH - 2 * BODY_MARGIN);
	u8g2_DrawStr(&u8g2, 4, BODY_LINE_5, line);
}
```

- [ ] **Step 4: Update `render_setup_page`**

```c
static void render_setup_page(lifecycle_phase_t phase,
                              const network_state_t *net)
{
	char line[MAX_LINE_BYTES];
	char hostname[WIFI_SSID_LEN + sizeof(".local")];
	const char *ip = net->sta_ip[0] != '\0' ? net->sta_ip : "192.168.4.1";

	(void)phase;

	u8g2_SetFont(&u8g2, FONT_BODY);

	draw_centered_text("Setup", BODY_LINE_1);

	draw_safe_label("WiFi: ", net->ap_ssid, 4, BODY_LINE_2,
                        OLED_WIDTH - 2 * BODY_MARGIN);

	snprintf(line, sizeof(line), "Pass: openair123");
	u8g2_DrawStr(&u8g2, 4, BODY_LINE_3, line);

	snprintf(line, sizeof(line), "IP: %s", ip);
	string_utf8_truncate_width(line, line, sizeof(line), &u8g2,
                                   OLED_WIDTH - 2 * BODY_MARGIN);
	u8g2_DrawStr(&u8g2, 4, BODY_LINE_4, line);

	snprintf(hostname, sizeof(hostname), "%s.local", net->ap_ssid);
	string_utf8_safe_copy(line, hostname, sizeof(line));
	string_utf8_truncate_width(line, line, sizeof(line), &u8g2,
                                   OLED_WIDTH - 2 * BODY_MARGIN);
	u8g2_DrawStr(&u8g2, 4, BODY_LINE_5, line);
}
```

- [ ] **Step 5: Update `render_data_link_page` to use safe width truncation**

For "Mode: %s", truncate to fit:

```c
	snprintf(line, sizeof(line), "Mode: %s", state.mode);
	string_utf8_truncate_width(line, line, sizeof(line), &u8g2,
                                   OLED_WIDTH - 2 * BODY_MARGIN);
	u8g2_DrawStr(&u8g2, 4, BODY_LINE_2, line);
```

- [ ] **Step 6: Build and verify**

```bash
idf.py build
```

Fix any compiler errors (likely missing include or constant name collisions).

- [ ] **Step 7: Commit**

```bash
git add main/display_pages.c main/display_pages.h
git commit -m "feat(display_pages): safe UTF-8 rendering and buffer sizing

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

## Task 4: Add AP/STA stop APIs to `wifi_manager`

**Files:**
- Modify: `main/wifi_manager.h`
- Modify: `main/wifi_manager.c`
- Test: build

**Interfaces:**
- Produces:
  - `bool wifi_manager_is_sta_connected(void);`
  - `void wifi_manager_stop_ap(void);`
  - `void wifi_manager_stop_sta(void);`

- [ ] **Step 1: Add declarations to `main/wifi_manager.h`**

After `int8_t wifi_manager_get_rssi(void);`, add:

```c
bool wifi_manager_is_sta_connected(void);
void wifi_manager_stop_ap(void);
void wifi_manager_stop_sta(void);
```

- [ ] **Step 2: Implement in `main/wifi_manager.c`**

Add the include near the top:

```c
#include "esp_timer.h"
```

Add a static timer handle after `s_sta_netif`:

```c
static esp_timer_handle_t s_ap_stop_timer;
```

Add the timer callback and the new public functions after `wifi_manager_get_rssi()`:

```c
static void ap_stop_timer_callback(void *arg)
{
	(void)arg;
	wifi_manager_stop_ap();
}

bool wifi_manager_is_sta_connected(void)
{
	bool connected;

	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	connected = g_network_state.sta_connected;
	xSemaphoreGive(g_network_state_mutex);
	return connected;
}

void wifi_manager_stop_ap(void)
{
	bool had_ap;

	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	had_ap = g_network_state.ap_active;
	g_network_state.ap_active = false;
	g_network_state.ap_client_count = 0;
	xSemaphoreGive(g_network_state_mutex);

	if (!had_ap)
		return;

	ESP_LOGI(TAG, "Stopping AP");

	wifi_mode_t mode;
	if (esp_wifi_get_mode(&mode) != ESP_OK)
		mode = WIFI_MODE_APSTA;

	if (mode == WIFI_MODE_AP) {
		ESP_ERROR_CHECK(esp_wifi_stop());
	} else if (mode == WIFI_MODE_APSTA) {
		ESP_ERROR_CHECK(esp_wifi_stop());
		ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
		ESP_ERROR_CHECK(esp_wifi_start());
		ESP_ERROR_CHECK(esp_wifi_connect());
	}
}

void wifi_manager_stop_sta(void)
{
	bool had_sta;

	xSemaphoreTake(g_network_state_mutex, portMAX_DELAY);
	had_sta = g_network_state.sta_connected ||
	          g_network_state.sta_ssid[0] != '\0';
	g_network_state.sta_connected = false;
	g_network_state.sta_ip[0] = '\0';
	g_network_state.rssi = 0;
	xSemaphoreGive(g_network_state_mutex);

	if (!had_sta)
		return;

	ESP_LOGI(TAG, "Stopping STA");

	wifi_mode_t mode;
	if (esp_wifi_get_mode(&mode) != ESP_OK)
		mode = WIFI_MODE_APSTA;

	if (mode == WIFI_MODE_STA) {
		ESP_ERROR_CHECK(esp_wifi_stop());
	} else if (mode == WIFI_MODE_APSTA) {
		ESP_ERROR_CHECK(esp_wifi_stop());
		ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
		ESP_ERROR_CHECK(esp_wifi_start());
	}
}
```

Create the timer in `wifi_manager_init()` after `esp_wifi_start()`:

```c
	const esp_timer_create_args_t ap_stop_timer_args = {
	    .callback = &ap_stop_timer_callback,
	    .name = "ap_stop",
	};
	ESP_ERROR_CHECK(esp_timer_create(&ap_stop_timer_args, &s_ap_stop_timer));
```

- [ ] **Step 3: Update STA-GOT-IP handler to defer AP stop**

In `wifi_event_handler`, inside `IP_EVENT_STA_GOT_IP`, after setting `sta_connected = true`, add:

```c
			/* Successful STA connection: close provisioning AP after
			 * leaving the Wi-Fi event context.
			 */
			ESP_ERROR_CHECK(esp_timer_start_once(s_ap_stop_timer, 1));
```

Do **not** call `wifi_manager_stop_ap()` directly from the event handler.

- [ ] **Step 4: Build and verify**

```bash
idf.py build
```

- [ ] **Step 5: Commit**

```bash
git add main/wifi_manager.h main/wifi_manager.c
git commit -m "feat(wifi_manager): add AP/STA stop APIs and stop AP on STA success

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

## Task 5: Wire lifecycle exits to AP/STA stop functions

**Files:**
- Modify: `main/lifecycle.c`
- Test: build + runtime provisioning timeout test

**Interfaces:**
- Consumes: `wifi_manager_stop_ap()`, `wifi_manager_stop_sta()`, `wifi_manager_is_sta_connected()`.

- [ ] **Step 1: Include `wifi_manager.h` in `main/lifecycle.c`**

```c
#include "wifi_manager.h"
```

- [ ] **Step 2: Update `phase_timer_callback`**

Replace the body with:

```c
static void phase_timer_callback(void *arg)
{
	(void)arg;

	xSemaphoreTake(g_phase_mutex, portMAX_DELAY);
	s_phase_timer_expired = true;

	bool sta_connected = wifi_manager_is_sta_connected();

	if (g_phase == PHASE_BOOT_CONFIG) {
		if (s_ap_client_count == 0 && !sta_connected) {
			ESP_LOGI(TAG,
				 "3-minute timeout, no clients and no STA; stopping AP+STA");
			wifi_manager_stop_ap();
			wifi_manager_stop_sta();
		}
		g_phase = PHASE_NORMAL_RUN;
		notify_display();
	}

	xSemaphoreGive(g_phase_mutex);
}
```

- [ ] **Step 3: Update `lifecycle_set_ap_client_count`**

Replace the function body with:

```c
void lifecycle_set_ap_client_count(uint8_t count)
{
	xSemaphoreTake(g_phase_mutex, portMAX_DELAY);
	s_ap_client_count = count;

	if (s_ap_client_count == 0 && s_phase_timer_expired &&
	    g_phase == PHASE_BOOT_CONFIG) {
		ESP_LOGI(TAG,
			 "Boot-config ended with no AP clients; stopping AP");
		g_phase = PHASE_NORMAL_RUN;
		wifi_manager_stop_ap();
		notify_display();
	}

	xSemaphoreGive(g_phase_mutex);
}
```

- [ ] **Step 4: Build and verify**

```bash
idf.py build
```

- [ ] **Step 5: Commit**

```bash
git add main/lifecycle.c
git commit -m "feat(lifecycle): stop AP/STA on provisioning timeout and phase exit

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

## Task 6: Add input length validation to `web_server`

**Files:**
- Modify: `main/web_server.c`
- Test: build + HTTP API tests with over-long fields

**Interfaces:**
- Consumes: `WIFI_SSID_LEN`, `WIFI_PASS_LEN`, `UPLINK_DEVICE_NAME_LEN`, `HOST_LEN`, `TOKEN_LEN`, `TOPIC_LEN`, `USER_LEN` from `nvs_config.h`.
- Produces: static helper `validate_config_lengths()`.

- [ ] **Step 1: Add length validation helper in `main/web_server.c`**

After the `json_escape` function, add:

```c
#define WIFI_SSID_MAX_LEN     (WIFI_SSID_LEN - 1)
#define WIFI_PASS_MAX_LEN     (WIFI_PASS_LEN - 1)
#define UPLINK_NAME_MAX_LEN   (UPLINK_DEVICE_NAME_LEN - 1)
#define HOST_MAX_LEN          (HOST_LEN - 1)
#define TOKEN_MAX_LEN         (TOKEN_LEN - 1)
#define TOPIC_MAX_LEN         (TOPIC_LEN - 1)
#define USER_MAX_LEN          (USER_LEN - 1)

static bool field_too_long(const char *body, const char *key,
                           size_t max_len)
{
	char tmp[POST_BUF_SIZE + 1];

	if (!parse_form_field(body, key, tmp, sizeof(tmp)))
		return false;
	return strlen(tmp) > max_len;
}

static bool validate_config_lengths(httpd_req_t *req, const char *body)
{
	const struct {
		const char *key;
		size_t max_len;
	} checks[] = {
	    {"wifi_ssid", WIFI_SSID_MAX_LEN},
	    {"wifi_pass", WIFI_PASS_MAX_LEN},
	    {"uplink_device_name", UPLINK_NAME_MAX_LEN},
	    {"tb_host", HOST_MAX_LEN},
	    {"tb_token", TOKEN_MAX_LEN},
	    {"mqtt_host", HOST_MAX_LEN},
	    {"mqtt_user", USER_MAX_LEN},
	    {"mqtt_pass", TOKEN_MAX_LEN},
	    {"mqtt_topic", TOPIC_MAX_LEN},
	};

	for (size_t i = 0; i < sizeof(checks) / sizeof(checks[0]); i++) {
		if (field_too_long(body, checks[i].key, checks[i].max_len)) {
			httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
				            "Field too long");
			return false;
		}
	}
	return true;
}
```

- [ ] **Step 2: Call validation in `api_config_post_handler` and `config_post_handler`**

In `api_config_post_handler`, after `update_config_from_body(&cfg, body);` and before the empty-SSID check, add:

```c
	if (!validate_config_lengths(req, buf))
		return ESP_FAIL;
```

In `config_post_handler`, after reading the body and before loading config, add:

```c
	if (!validate_config_lengths(req, buf))
		return ESP_FAIL;
```

- [ ] **Step 3: Build and verify**

```bash
idf.py build
```

- [ ] **Step 4: Commit**

```bash
git add main/web_server.c
git commit -m "feat(web_server): validate config field lengths before saving

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

## Task 7: Full build, format, and static checks

**Files:**
- All modified files
- Test: `idf.py build`, `pre-commit run --all-files`

- [ ] **Step 1: Run full build**

```bash
idf.py fullclean
idf.py set-target esp32c3
idf.py build
```
Expected: build succeeds with no new warnings.

- [ ] **Step 2: Run pre-commit**

```bash
pre-commit run --all-files
```
Expected: clang-format and any other hooks pass.

- [ ] **Step 3: Commit any formatting fixes**

```bash
git add -u
git commit -m "style: apply formatting and final build fixes

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

## Task 8: Runtime verification

**Files:** None (runtime tests on device)

- [ ] **Step 1: Flash firmware and verify carousel**

```bash
idf.py -p /dev/ttyUSB0 flash monitor
```
- Confirm Home/Network/Setup/Data Link rotate with correct timing in both phases.
- Confirm Sensor Error overlay still works (disconnect SCD41 or trigger fault).

- [ ] **Step 2: Verify AP/STA exits**

- Provision Wi-Fi: AP should stop after STA gets IP.
- Factory reset, leave AP idle: after 3 minutes both AP and STA should stop.

- [ ] **Step 3: Verify Chinese/UTF-8 handling**

- Use web UI or API to set a UTF-8 SSID, e.g. `测试网络`.
- Confirm web saves without crash.
- Confirm OLED Network/Setup pages show `[non-ASCII]` placeholder.

- [ ] **Step 4: Verify length validation**

- POST 40-byte SSID to `/api/config`: expect HTTP 400.
- POST 32-byte ASCII SSID: expect success.

- [ ] **Step 5: Final commit of any test fixes**

If any runtime issues required code changes, commit them with a descriptive message.

---

## Spec Coverage Check

| Spec Section | Implementing Task(s) |
|--------------|---------------------|
| Four-page carousel in both phases | Task 2 |
| Phase-dependent dwell times | Task 2 |
| Sensor Error overlay unchanged | Task 3 (no change) |
| AP stop on STA success | Tasks 4, 5 |
| AP+STA stop on timeout with no clients/STA | Task 5 |
| AP stop on phase transition with no clients | Task 5 |
| UTF-8 safe truncate helpers | Task 1 |
| OLED placeholder for non-ASCII | Task 3 |
| Buffer sizing from source | Task 3 |
| Config field length validation | Task 6 |
| Build/style verification | Task 7 |
| Runtime verification | Task 8 |

## Placeholder Scan

No TBD, TODO, "implement later", or vague steps remain. Every step contains exact file paths, code, commands, and expected outcomes.
