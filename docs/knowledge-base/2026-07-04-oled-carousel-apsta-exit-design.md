# OLED Carousel, AP/STA Exit, and String Safety Design

Date: 2026-07-04

## Overview

This spec consolidates three related improvements for AuraNode:

1. Unify the OLED page carousel so the same four content pages rotate in both
   provisioning (boot-config) and normal-run phases, with phase-dependent dwell
   times.
2. Give both AP mode and STA mode explicit exit conditions after provisioning.
3. Handle Chinese and other non-ASCII text safely on the OLED, and fix string
   buffer sizing/validation so that overflow cannot happen before rendering.

## Page Carousel

### Pages

The OLED always shows four content pages in rotation:

- Home
- Network
- Setup
- Data Link

The Sensor Error page remains an overlay: when `g_sensor_fault` is true the
screen clears and shows only the sensor error message, pausing the carousel.

### Transition order

In both `PHASE_BOOT_CONFIG` and `PHASE_NORMAL_RUN` the next page is:

```
HOME -> NETWORK -> SETUP -> DATA_LINK -> HOME
```

The `lifecycle_phase_t` value no longer changes which pages exist; it only
selects dwell times.

### Dwell times

| Phase            | Home | Network / Setup / Data Link |
|------------------|------|-----------------------------|
| Boot config      | 5 s  | 2.5 s                       |
| Normal run       | 10 s | 2 s                         |

Implementation:
- `display_pages_next()` ignores `phase` and cycles all four pages.
- `display_pages_dwell_ms()` keeps the phase parameter and returns the times
  above.
- The status bar continues to draw four page dots.

## AP / STA Exit Mechanisms

### Goals

- On successful STA connection: stop broadcasting the AP so the device lives
  only as a station.
- On provisioning timeout without a STA connection and with no AP clients:
  power down both AP and STA.
- When the boot-config phase ends and no client is connected to the AP: stop
  the AP.

### New wifi_manager interfaces

```c
bool wifi_manager_is_sta_connected(void);
void wifi_manager_stop_ap(void);
void wifi_manager_stop_sta(void);
```

`wifi_manager_stop_ap()`:
- Set `g_network_state.ap_active = false` and `ap_client_count = 0`.
- Call `esp_wifi_stop()` if the current mode includes AP, then restart in
  `WIFI_MODE_STA` if STA is still wanted.
- Keep the STA config intact across the mode change.

`wifi_manager_stop_sta()`:
- Set `g_network_state.sta_connected = false` and clear `sta_ip`/`rssi`.
- Call `esp_wifi_disconnect()` and `esp_wifi_stop()` if the current mode is
  `WIFI_MODE_STA`, then restart in `WIFI_MODE_AP` if AP is still wanted.

`wifi_manager_is_sta_connected()` returns `g_network_state.sta_connected`.

### Exit conditions

1. **STA success -> close AP**
   - Trigger: `IP_EVENT_STA_GOT_IP`.
   - Action: `wifi_manager_stop_ap()`.
   - AP clients are dropped; this is intentional.

2. **Boot-config timeout with no clients and no STA**
   - Trigger: 3-minute phase timer expires with `ap_client_count == 0` and
     `sta_connected == false`.
   - Action: `wifi_manager_stop_ap()` then `wifi_manager_stop_sta()`.

3. **Phase transition with no AP clients**
   - Trigger: `lifecycle_set_phase(PHASE_NORMAL_RUN)` or the existing
     client-count callback decides to leave boot config.
   - Action: if `ap_client_count == 0`, `wifi_manager_stop_ap()`.

4. **STA failure exit (kept available)**
   - If STA later disconnects after a successful setup, the uplink task already
     sees `sta_connected == false` and backs off.  Explicit
     `wifi_manager_stop_sta()` is reserved for the provisioning-failure case
     above and any future power-save use cases.

### State machine

The lifecycle module continues to own the phase and the 3-minute timer.  The
wifi_manager owns the radio transitions.  All decisions read
`g_network_state` under its mutex.

## Chinese and String Safety

### Constraints discovered

- The current u8g2 fonts (`u8g2_font_helvB10_tf`, `u8g2_font_6x12_tf`,
  `u8g2_font_6x10_tf`, `u8g2_font_inb21_mn`) do not contain CJK glyphs.
- The shipped `nixy4/u8g2` component does not include a CJK font subset.
- 802.11 SSIDs are 0-32 **bytes**, not characters, and may be UTF-8.
- The existing `truncate()` helper in `display_pages.c` is byte-based and can
  split a multi-byte UTF-8 sequence.

### Principle: fix length at the source

For every displayed or stored string we define:

- **Logical max bytes** (`L`) — protocol or API limit (e.g. SSID 32 B,
  Wi-Fi password 64 B, MQTT host 63 B).
- **Display max width in pixels** (`W`) — derived from the OLED width (128 px)
  and the font used for that line.
- **Render buffer size** — `prefix_len + L + 1`, never a magic number.

A string is stored at its logical size.  When rendering, if the rendered width
exceeds `W` we truncate at a valid UTF-8 boundary and/or replace unsupported
code points with a safe substitute.  Truncation is a last-resort display step,
not a fix for an undersized buffer.

Each render buffer is sized for the longest line that can be built from that
buffer: `longest_prefix_len + L + 1`.  For example, a line showing
`"STA: <ssid>"` needs `5 + 32 + 1 = 38` bytes.  A shared `line[]` buffer must
be at least as large as the longest line it is asked to hold.

### String utilities (`string_utils.h` / `.c`)

Add a small helper module in `main/`:

```c
/* Truncate `in` so the result is at most `max_bytes` bytes and ends on a
 * valid UTF-8 code-point boundary.  Output is always NUL-terminated.
 */
void string_utf8_truncate_bytes(char *out, const char *in, size_t max_bytes);

/* Truncate `in` so that u8g2_GetStrWidth(out) <= max_width_px.
 * Stops on a UTF-8 boundary.  ASCII-only fallback when the font cannot
 * measure the content.
 */
void string_utf8_truncate_width(char *out, const char *in,
                                u8g2_uint_t max_width_px,
                                const uint8_t *font);

/* Return true if every code point in `in` is in the Basic Latin range
 * (U+0000..U+007F).  Used to decide whether the OLED can render the string.
 */
bool string_is_basic_latin(const char *in);

/* Copy at most `dest_size - 1` bytes, guaranteeing NUL termination and
 * never splitting a UTF-8 sequence at the boundary.
 */
void string_utf8_safe_copy(char *out, const char *in, size_t dest_size);
```

### OLED rendering rules

1. All internal literal labels ("CO2", "ppm", "Network", etc.) remain ASCII.
2. For dynamic fields that may be UTF-8 (SSID, uplink device name, host):
   - If `string_is_basic_latin()` returns true, render directly and truncate to
     pixel width if necessary.
   - If it returns false, render a placeholder so the user sees something
     meaningful instead of blank or garbage:
     - SSID fields: `"AP: [non-ASCII]"` or `"STA: [non-ASCII]"`.
     - Other fields: replace each non-ASCII byte sequence with `'?'` using
       `string_utf8_truncate_width`.
3. The `truncate()` helper in `display_pages.c` is removed and replaced by the
   new utilities.
4. Every `u8g2_DrawStr` call must place text inside `x=0..128`.  Where a line
   is right-aligned, compute `x = 128 - width` and clamp to `x >= 0`.

### Config/API validation

`web_server.c` already uses `strlcpy` for length safety, but it does not reject
over-long input before copying.  Add explicit checks:

- `wifi_ssid`: max 32 bytes (excluding trailing NUL).
- `wifi_pass`: max 64 bytes.
- `uplink_device_name`: max 32 bytes.
- `tb_host`, `mqtt_host`: max 63 bytes (DNS label / hostname practical limit).
- `tb_token`, `mqtt_pass`, `mqtt_topic`: max 64 bytes.
- `mqtt_user`: max 32 bytes.
- `uplink_interval_s`: 1..3600.
- `mqtt_port`: 1..65535.

On violation the API returns `HTTPD_400_BAD_REQUEST` with a plain-text reason.

### Buffer audit changes

The following buffer and truncation issues will be fixed:

- `display_pages.c`:
  - `line[40]` is shared by several lines.  The longest line it may hold is
    `"AP IP: " + 32-byte SSID + NUL = 40` bytes, so `line[40]` is exactly the
    minimum; use `line[48]` to leave margin and guarantee room for every
    prefix + SSID combination.
  - Replace the hard-coded `21` byte truncation with pixel-based truncation
    using the font in use.  Derive `21` from `128 px / ~6 px per char` only as
    a fallback upper bound, not as a byte limit.
  - `render_home_page`: `buf[32]` is sufficient for numeric CO2/T/RH, keep.
  - `render_setup_page`: `"%s.local"` with a 32-byte AP SSID needs
    `32 + 6 + 1 = 39` bytes; use a dedicated buffer sized for the hostname.

- `web_server.c`:
  - `tmp[128]` is larger than any one field but the form parser can still
    receive a very long value.  Add the explicit length checks above.
  - JSON response buffers (`json[128]`, `json[512]`, `json[1024]`): verify
    worst-case escaped content fits; enlarge if a backslash-escaped 32-byte
    SSID plus JSON framing would overflow.

- `uplink_task.c`:
  - `payload[128]` telemetry JSON is fixed-format numeric; verify max length.
  - `s_public_state.mode[16]` matches `uplink_mode[16]`; OK.

- `wifi_manager.h`:
  - `sta_ssid[33]` and `ap_ssid[33]` match 32-byte SSID + NUL; OK.
  - `sta_ip[16]` matches IPv4 string + NUL; OK.

## Testing and Verification

1. Build the firmware with `idf.py build` and confirm no new warnings.
2. Run through provisioning:
   - Connect phone to AP -> verify carousel shows four pages with 5 s / 2.5 s
     timing.
   - Save Wi-Fi credentials -> verify AP stops and device becomes STA-only.
3. Run provisioning timeout:
   - Leave AP idle for 3 minutes -> verify both AP and STA stop.
4. Chinese SSID test:
   - Configure a UTF-8 SSID (or select one in scan) -> verify no crash, web
     still saves, OLED shows placeholder text.
5. String overflow test:
   - Send API config with 40-byte SSID -> expect 400 error.
   - Send 32-byte ASCII SSID -> accepted and rendered safely.
6. OLED boundary test:
   - Verify every page draws within 0..127 x and 0..63 y with no clipped text.

## Files expected to change

- `main/display_pages.c` — carousel order, dwell constants, render helpers,
  buffer sizes, UTF-8 safe truncation.
- `main/display_pages.h` — possibly add helper prototypes or constants.
- `main/display.c` — dwell call stays the same; verify no regression.
- `main/lifecycle.c` — add explicit AP/STA shutdown coordination on timeout.
- `main/wifi_manager.c` / `.h` — add `wifi_manager_stop_ap`,
  `wifi_manager_stop_sta`, `wifi_manager_is_sta_connected`.
- `main/web_server.c` — add input length validation.
- `main/string_utils.c` / `.h` — new helper module.
- `main/CMakeLists.txt` — add `string_utils.c`.
