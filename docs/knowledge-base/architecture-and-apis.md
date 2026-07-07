# AuraNode Knowledge Base — Architecture and APIs

## Build configuration

- **ESP-IDF version**: v6.0.2.
- **Target**: `esp32c3` (RISC-V, single-core).
- **Project name**: `auranode` in top-level `CMakeLists.txt`.
- `MINIMAL_BUILD ON` means only components required by `main` and the bootloader are linked.
- Any new driver component (e.g. `esp_driver_i2c`, `esp_timer`) or custom SCD40/OLED component must be added to `main/CMakeLists.txt` via `PRIV_REQUIRES` or `REQUIRES`.

### Notable `sdkconfig` selections

- `CONFIG_IDF_TARGET="esp32c3"`, `CONFIG_IDF_TARGET_ARCH="riscv"`.
- `CONFIG_SOC_CPU_CORES_NUM=1`, `CONFIG_FREERTOS_UNICORE=y`.
- `CONFIG_SOC_I2C_SUPPORTED=y`, `CONFIG_SOC_I2C_NUM=1` (one I2C peripheral).
- `CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ=160`.
- Flash: 2 MB, DIO mode, 80 MHz.
- Console UART at 115200 baud.

## Runtime architecture

- Entry point: `void app_main(void)` called by ESP-IDF after the FreeRTOS scheduler is already running.
- Application logic should run in FreeRTOS tasks or on an `esp_timer` periodic timer.
- `CONFIG_FREERTOS_UNICORE` is forced on; do not use dual-core APIs.
- Driver headers in v6.0 no longer implicitly include FreeRTOS headers — include them explicitly.

## ESP-IDF I2C master driver

Use `driver/i2c_master.h` (the legacy `driver/i2c.h` is end-of-life in v6.0 and will be removed in v7.0).

### Bus configuration

```c
i2c_master_bus_config_t i2c_mst_config = {
    .i2c_port = I2C_NUM_0,
    .sda_io_num = GPIO_NUM_X,
    .scl_io_num = GPIO_NUM_Y,
    .clk_source = I2C_CLK_SRC_DEFAULT,
    .glitch_ignore_cnt = 7,
    .intr_priority = 0,
    .trans_queue_depth = 0,
    .flags = {
        .enable_internal_pullup = true,
    },
};
```

### Device configuration

```c
i2c_device_config_t dev_cfg = {
    .dev_addr_length = I2C_ADDR_BIT_LEN_7,
    .device_address = 0x3C,   // or 0x62 for SCD40, etc.
    .scl_speed_hz = 100000,
    .scl_wait_us = 0,
};
```

### Lifecycle / transfer functions

- `i2c_new_master_bus(&i2c_mst_config, &bus_handle)`
- `i2c_master_bus_add_device(bus_handle, &dev_cfg, &dev_handle)`
- `i2c_master_transmit(dev_handle, write_buf, write_len, timeout_ms)`
- `i2c_master_receive(dev_handle, read_buf, read_len, timeout_ms)`
- `i2c_master_transmit_receive(dev_handle, write_buf, write_len, read_buf, read_len, timeout_ms)`
- `i2c_master_probe(bus_handle, device_address, timeout_ms)`
- `i2c_master_bus_rm_device(dev_handle)`
- `i2c_del_master_bus(bus_handle)`

### I2C implementation notes for AuraNode

- SCD40 uses 100 kHz standard mode and long command execution delays; use `vTaskDelay()` or `esp_timer` between command and read.
- OLED command/data writes fit a single `i2c_master_transmit()` per payload.
- SCD40 `read_measurement` should separate the command write and the 9-byte read (or use `i2c_master_transmit_receive` with the correct delay).
- In v6.0, a slave NACK is reported as `ESP_ERR_INVALID_RESPONSE` (not the v5 `ESP_ERR_INVALID_STATE`).
- Internal pull-ups can be enabled for prototyping, but external pull-ups (2–5 kΩ) are recommended for reliable operation.

## GPIO

Include `driver/gpio.h`.

```c
gpio_config_t cfg = {
    .pin_bit_mask = (1ULL << GPIO_NUM_X),
    .mode = GPIO_MODE_OUTPUT,
    .pull_up_en = GPIO_PULLUP_DISABLE,
    .pull_down_en = GPIO_PULLDOWN_DISABLE,
    .intr_type = GPIO_INTR_DISABLE,
};
gpio_config(&cfg);
gpio_set_level(GPIO_NUM_X, 1);
```

No GPIO reset or power-control lines are currently used for the OLED or the sensor; the I2C driver configures SCL/SDA internally when the pins are passed in `i2c_master_bus_config_t`.

## FreeRTOS patterns

- `xTaskCreate(...)` for long-running tasks.
- `vTaskDelay(pdMS_TO_TICKS(ms))` for delays.
- Do not call `vTaskStartScheduler`; it is already running.
- Built-in tasks: idle, `Tmr Svc`, `main`, `esp_timer`.
- `esp_timer` task runs at priority 22 by default; `main` at priority 1.

## sensor_state

`main/sensor_state.c` / `main/sensor_state.h` owns the shared sensor data and the sensor fault flag:

```c
esp_err_t sensor_state_init(void);
void sensor_state_set_fault(bool fault);
bool sensor_state_is_fault(void);
```

- `g_sensor_data` and `g_sensor_data_mutex` are declared here.
- The fault flag is read by `display_pages.c` to decide whether to render the Sensor Error page, and set/cleared by the SCD41 reader task.

## time_utils

`main/time_utils.h` provides a millisecond-resolution monotonic timestamp:

```c
int64_t time_ms(void);
```

Use it for session timeouts, rate-limit windows, and uplink "last success" tracking instead of relying on wall-clock time.

## ESP timer (optional)

Include `esp_timer.h`.

```c
esp_timer_create_args_t timer_args = {
    .callback = &my_periodic_callback,
    .arg = NULL,
    .dispatch_method = ESP_TIMER_TASK,
    .name = "sensor_tick",
};
esp_timer_handle_t timer;
esp_timer_create(&timer_args, &timer);
esp_timer_start_periodic(timer, 5000000); // 5 s
```

Keep callbacks short and non-blocking. Use a task notification or semaphore to wake a worker task for I2C work.

## v6.0 migration notes relevant to AuraNode

- The monolithic `driver` component is deprecated. Use individual `esp_driver_xxx` components and add them to `main/CMakeLists.txt`.
- Public driver headers no longer implicitly include FreeRTOS headers.
- `driver/periph_ctrl.h` is removed; clock gating is handled by the driver layer.

## Kconfig options to watch

- I2C: `CONFIG_I2C_ISR_IRAM_SAFE`, `CONFIG_I2C_ENABLE_DEBUG_LOG`.
- FreeRTOS: `CONFIG_FREERTOS_UNICORE`, `CONFIG_FREERTOS_TIMER_TASK_STACK_DEPTH`, `CONFIG_FREERTOS_TIMER_TASK_PRIORITY`.
- ESP timer: `CONFIG_ESP_TIMER_SUPPORTS_ISR_DISPATCH_METHOD`, `CONFIG_ESP_TIMER_TASK_STACK_SIZE`.
- Main task: `CONFIG_ESP_MAIN_TASK_STACK_SIZE`.

## Component dependencies to add

When implementing drivers, update `main/CMakeLists.txt`:

```cmake
idf_component_register(SRCS "auranode_main.c" "scd41.c" "display.c"
                           "display_pages.c" "sensor_state.c" "lifecycle.c"
                           "wifi_manager.c" "mdns_manager.c" "nvs_config.c"
                           "system_commands.c" "web_server.c" "form_field.c"
                           "uplink_task.c" "string_utils.c" "cert_manager.c"
                           "config_manager.c"
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_driver_i2c nixy4__u8g2 esp_timer
                                esp_wifi esp_netif esp_event nvs_flash
                                mdns efuse esp_http_server esp_https_server
                                esp_http_client mqtt esp-tls)
```

(Adjust based on the actual implementation.)

## OLED display driver

For the 1.3" SH1106 OLED, we use **u8g2** as an external component from the
Espressif Component Registry. The manifest is `main/idf_component.yml`:

```yaml
dependencies:
  idf: ">=4.1.0"
  nixy4/u8g2: ^0.1.4
  espressif/mdns: '*'
  espressif/mqtt: '*'
```

Then add `nixy4__u8g2` to `REQUIRES` in `main/CMakeLists.txt`:

```cmake
REQUIRES esp_driver_i2c nixy4__u8g2
```

u8g2 setup for the 128×64 SH1106 module:

```c
#include "u8g2.h"

static u8g2_t u8g2;

u8g2_Setup_sh1106_i2c_128x64_winstar_f(
    &u8g2, U8G2_R2,
    u8x8_byte_hw_i2c,
    u8x8_gpio_and_delay);
u8g2_InitDisplay(&u8g2);
u8g2_SetPowerSave(&u8g2, 0);
```

The byte-level callback `u8x8_byte_hw_i2c` forwards u8g2 transactions to
ESP-IDF's `i2c_master_transmit`, reusing the same bus handle already created for
the SCD41. The OLED slave address is probed at both `0x3C` and `0x3D`; whichever
responds first is used.

The `nixy4/u8g2` component is missing `esp_driver_gpio` in its `REQUIRES`. Run
`./tools/apply_u8g2_patch.sh` after re-downloading managed components so that
`esp_driver_gpio` is injected correctly.

ESP-IDF v6.0.2 also bundles `esp_lcd` with a native SSD1306 panel driver, but it
does not support SH1106 out of the box. See the full home-page design spec at
`docs/superpowers/specs/2026-07-02-oled-home-page-design.md`.

## Lifecycle phase management

`main/lifecycle.c` manages the boot-config vs. normal-run phase:

- `PHASE_BOOT_CONFIG` — the device starts in this phase. It runs the AP+STA bootstrap for up to 3 minutes while the user can connect to the provisioning AP and configure Wi-Fi/uplink settings.
- `PHASE_NORMAL_RUN` — entered when the 3-minute timer expires, when the last AP client disconnects after the timer expired, or when the firmware decides bootstrap is complete.

Key functions:

- `lifecycle_init()` — creates the phase mutex and starts the one-shot 3-minute `esp_timer`.
- `lifecycle_get_phase()` / `lifecycle_set_phase()` — read/write the current phase under a mutex.
- `lifecycle_set_ap_client_count(uint8_t count)` — notifies the lifecycle module of AP client connect/disconnect events.

The phase is exposed to `display.c` via a task notification so the OLED can switch pages accordingly.

When the boot-config timeout expires or the last AP client disconnects after the
timeout, the lifecycle code queues the AP stop request through
`system_commands_wifi_stop_ap()` instead of calling `wifi_manager_stop_ap()`
directly. This keeps the Wi-Fi mode switch out of the event/timer context. The
phase is switched to `PHASE_NORMAL_RUN` only after the command is successfully
queued; if the queue is full, the phase remains `PHASE_BOOT_CONFIG` and the error
is logged.

## system_commands queue

`main/system_commands.c` provides a single FreeRTOS queue for blocking,
flash, or radio operations:

- `system_commands_reboot_delay_ms(uint32_t delay_ms)`
- `system_commands_factory_reset()`
- `system_commands_wifi_stop_ap()` — returns `bool`; queue failure is reported to the caller.
- `system_commands_wifi_stop_sta()` — returns `bool`; queue failure is reported to the caller.

The `command_task` runs at priority 2 with a 4096-byte stack (Wi-Fi API calls
need more headroom than a simple reboot/reset) and executes these operations
serially. All four public queue functions delegate to an internal
`queue_command()` helper. Factory reset always runs inside `command_task`; it is
never executed synchronously from the HTTP server task or any other caller.

## Wi-Fi manager stop APIs

`main/wifi_manager.c` exposes two stop functions in addition to `wifi_manager_init()`:

- `wifi_manager_stop_ap()` — disables the AP. If the current mode is `APSTA`, it transitions to `STA` and reconnects. After stopping the interface it clears both AP and STA state so a subsequent `STA` mode switch failure does not leave stale STA data in `g_network_state`.
- `wifi_manager_stop_sta()` — disables the STA. If the current mode is `APSTA`, it transitions to `AP`.

These are used by `lifecycle.c` to tear down the bootstrap interfaces when boot-config ends.

## String utilities

`main/string_utils.c` provides small helpers used for safe OLED rendering and form handling:

- `string_utf8_safe_copy(char *out, const char *in, size_t dest_size)` — copies at most `dest_size - 1` bytes, never splitting a UTF-8 multi-byte sequence.
- `string_utf8_truncate_bytes(char *out, const char *in, size_t max_bytes)` — truncates to `max_bytes` while keeping UTF-8 valid.
- `string_utf8_truncate_width(char *out, const char *in, size_t dest_size, u8g2_t *u8g2, u8g2_uint_t max_width_px)` — truncates until the rendered string fits the given pixel width.
- `string_is_basic_latin(const char *in)` — returns `true` if every byte is ≤ 0x7F.

## Web server

The web server (`main/web_server.c`) is HTTPS-only on port 443. It uses an
ESP-IDF `esp_https_server` with a device-specific RSA self-signed certificate and
private key loaded from the app binary by `cert_manager`. There is no HTTP port.

Authentication is session-based. The session table is protected by a dedicated
mutex; `create_session()`, `validate_session()`, and `api_logout_post_handler()`
take the mutex around table reads/writes.

- `GET /` serves the gzipped single-page setup dashboard and is public, so the
  user can load the login UI on the first visit.
- `POST /api/login` accepts the AP password as `password` and returns a
  `Set-Cookie: sid=...; Secure; HttpOnly; SameSite=Strict` header.
- `POST /api/logout` clears the session cookie.
- All `/api/*` data/configuration/control endpoints and `POST /config` require a
  valid `sid` cookie; otherwise they return HTTP 401.

Rate limiting is applied per client IP: 20 requests within a 10-second window;
excess requests receive HTTP 429.

Sensitive fields (`mqtt_pass`, `wifi_pass`) are never returned by
`GET /api/config`, and POST bodies are not logged.

### Form-field parsing

URL-encoded form fields are parsed by `main/form_field.c`:

- `form_field_find(body, key, &field)` — locates the first occurrence of `key`.
- `form_field_decode(&field, out, out_len)` — decodes the value (`+` to space,
  `%XX` hex sequences) into `out`.
- `form_field_len(&field, &len)` — returns the decoded length without allocating
  a buffer.

The web server uses these helpers for login, config, and boolean fields. The
`http_insecure` checkbox is accompanied by a hidden field `value="off"`; when the
checkbox is unchecked, the hidden field submits `off`, which `parse_bool_field()`
treats as `false` so the setting can be disabled on save.

### Field-length validation

`main/web_server.c` validates the lengths of form fields in `/api/config`
before saving them to NVS. The limits are derived from `nvs_config.h`:

| Field | Max length (bytes) | Config field |
|---|---|---|
| `wifi_ssid` | 32 | `auranode_config_t.wifi_ssid` |
| `wifi_pass` | 64 | `auranode_config_t.wifi_pass` |
| `uplink_device_name` | 32 | `auranode_config_t.uplink_device_name` |
| `mqtt_host` | 63 | `auranode_config_t.mqtt_host` |
| `mqtt_user` | 31 | `auranode_config_t.mqtt_user` |
| `mqtt_pass` | 63 | `auranode_config_t.mqtt_pass` |
| `mqtt_topic` | 63 | `auranode_config_t.mqtt_topic` |
| `http_url` | 128 | `auranode_config_t.http_url` |

Validation returns HTTP 400 if any field exceeds its limit. The legacy
ThingsBoard fields (`tb_host`, `tb_token`) have been removed.

## NVS key map

`main/nvs_config.c` stores `auranode_config_t` under the namespace `"storage"` with these keys:

- `uplink_dev_name` — `uplink_device_name`
- `uplink_intval_s` — `uplink_interval_s`
- `wifi_ssid`, `wifi_pass`
- `uplink_mode`
- `mqtt_host`, `mqtt_port`, `mqtt_user`, `mqtt_pass`, `mqtt_topic`
- `http_url`, `http_insec` — HTTP/HTTPS uplink URL and insecure-skip flag
- `ap_password` — generated per-device AP/web-admin password

Older firmware stored `uplink_device_name` under the key `device_name`. On load, if `uplink_dev_name` is not present, the firmware opens a writable NVS handle, copies the value stored under the legacy key `device_name` to `uplink_dev_name`, commits the write, and propagates any error. This ensures the migration happens once and is not silently retried on every boot. New saves always write `uplink_dev_name`. The legacy ThingsBoard keys (`tb_host`, `tb_token`) are no longer used.

NVS encryption is enabled via `CONFIG_NVS_ENCRYPTION=y`. At first boot, if no encryption key configuration exists, `nvs_flash_generate_keys()` creates one. Factory reset erases the entire `nvs` partition with `nvs_flash_erase_partition("nvs")` so all user configuration is wiped; the HTTPS certificate and key remain available because they are embedded in the app binary.

## Device identity and AP password

The device identity is the hardware-derived AP SSID (`auranode-XXXX`, based on
last two bytes of the factory MAC). This is used for:

- Wi-Fi AP broadcast
- mDNS hostname (`auranode-XXXX.local`)
- OLED setup page

`uplink_device_name` is **only** the MQTT/HTTP client ID and is configurable
via the web UI; it does not affect AP SSID or mDNS.

At first boot, `config_manager_generate_ap_password()` creates an 8-character
AP password — four identical letters (same case) followed by four random digits
(e.g. `AAAA1234` or `cccc5678`) — and stores it in NVS under `ap_password`.
The same password is used for Wi-Fi AP authentication and for web admin login.

## HTTPS certificate and CA bundle

Build-time tooling generates the device certificate and CA bundle:

- `tools/generate_device_cert.py` — creates RSA 2048-bit self-signed cert/key.
- `tools/build_ca_bundle.py` — concatenates `./certs/*.pem` into
  `build/ca_bundle.pem`.

`main/CMakeLists.txt` embeds the device cert/key into the app binary using
`target_add_binary_data(... BINARY)`, so each production device image carries its
own HTTPS credentials. `cert_manager.c` reads the cert/key from the embedded
symbols `_binary_device_cert_pem_start` / `_binary_device_key_pem_start` rather
than from NVS. This keeps HTTPS working after factory reset, because the
certificate is part of the firmware image and not stored in the erased NVS
partition.

The CA bundle is embedded via `target_add_binary_data(... BINARY)` and copied
into a null-terminated RAM buffer at startup. ESP-IDF v6.0.2 treats a non-zero
`cert_len` / `certificate_len` as DER encoding, so both the HTTP client and the
MQTT client must be given `cert_len == 0` and a null-terminated PEM buffer. The
same applies to the MQTT broker verification certificate when using TLS.

## Wi-Fi manager

`main/wifi_manager.c` starts the device in `APSTA` mode and connects to a saved
STA SSID if one exists in NVS. If the STA association drops (e.g. transient
`WIFI_REASON_ASSOC_LEAVE`), the event handler automatically calls
`esp_wifi_connect()` again unless the device has intentionally been switched to
`AP`-only mode. This keeps the uplink task running after brief disconnections.

Use `-DDEVICE_HOSTNAME=auranode-XXXX.local` when running `idf.py build` to set
the certificate CN/SAN for a specific device image.

## Uplink modes

`main/uplink_task.c` supports three `uplink_mode` values:

- `none` — uplink task is idle.
- `mqtt` — connects to `mqtt_host:mqtt_port` using `mqtt_user`/`mqtt_pass`.
  Ports `8883` and `443` select TLS with the embedded CA bundle; other ports use plain TCP.
- `http` — POSTs JSON telemetry to `http_url`. HTTPS uses the embedded CA bundle
  unless `http_insecure` is set, which also skips certificate CN verification.

The legacy `thingsboard` mode has been removed.

`uplink_task_start(const auranode_config_t *cfg)` returns `esp_err_t`.
If the CA bundle cannot be loaded for a TLS-enabled configuration, the function
logs the error, disables uplink, and returns `ESP_OK` so boot can continue.
`uplink_get_state()` is safe to call before initialization: it returns a zeroed
state if the internal mutex has not been created. `uplink_state_name()` exposes
the human-readable state text.

### HTTP(S) error categorization and retry policy

`main/uplink_task.h` defines `uplink_error_category_t` and extends
`uplink_public_state_t` with `last_status_code`, `last_error_category`, and
`last_error_text[20]`. The HTTP publish path in `main/uplink_task.c` maps each
HTTP response code and ESP transport error to a category and a short OLED-safe
text string.

HTTP status code handling:

| Status | Category | OLED text example |
|---|---|---|
| `200` | success | `200 OK` |
| `3xx` | client/config | `3xx Redirect` |
| `400` | client/config | `400 Bad Request` |
| `401` | client/config | `401 Unauthorized` |
| `403` | client/config | `403 Forbidden` |
| `404` | client/config | `404 Not Found` |
| `405` | client/config | `405 Not Allowed` |
| `429` | client/config | `429 Too Many` |
| other `4xx` | client/config | `4xx Client` |
| `500`/`502`/`503`/`504` | server | `500 Server`, `502 Bad Gateway`, etc. |
| other `5xx` | server | `5xx Server` |

Transport/TLS/DNS errors are categorized by the underlying `esp_err_t` and, for
TLS failures, by `esp_http_client_get_and_clear_last_tls_error()`:

| Error source | Category | OLED text example |
|---|---|---|
| Hostname resolution failure | DNS | `DNS fail` |
| Certificate/CN/hostname verification failure | TLS cert | `TLS cert` |
| TLS handshake timeout | timeout | `TLS timeout` |
| Other TLS handshake failure | TLS | `TLS fail` |
| TCP connect failure | transport | `Connect fail` |
| Send/read/reset/incomplete | transport | `Send fail`, `Read fail`, `Conn reset`, `Incomplete` |
| Read timeout | timeout | `Timeout` |
| Bad URL / invalid transport | client/config | `Bad URL` |
| Too many redirects | client/config | `Redirect` |

Retry policy:

- `UPLINK_ERR_SERVER`, `UPLINK_ERR_TRANSPORT`, `UPLINK_ERR_TIMEOUT`,
  `UPLINK_ERR_DNS`, `UPLINK_ERR_TLS`, and `UPLINK_ERR_UNKNOWN` use exponential
  backoff from 2 s up to 60 s.
- `UPLINK_ERR_CLIENT` and `UPLINK_ERR_TLS_CERT` (configuration or certificate
  problems) retry at a fixed 60 s interval so a corrected configuration is
  picked up quickly instead of waiting for a long backoff.
- `UPLINK_ERR_NONE` resets the backoff to 2 s.

The OLED Data Link page (`main/display_pages.c`) shows the broad internal state
on line 3 (`State: Disconnected`/`Connecting`/`Connected`) and, whenever
`last_error_category != UPLINK_ERR_NONE`, replaces the usual `Last: <x> s ago`
line with `last_error_text`, truncated to the 120 px body width. This lets users
see concrete failure reasons such as `401 Unauthorized` or `DNS fail` without
changing the internal state machine.

## Release build

For production, run:

```bash
KEY_DIR=/secure/path/to/keys ./tools/release_build.sh
```

This enables Secure Boot V2 and Flash Encryption via
`sdkconfig.defaults.release`. Release builds use HMAC-based NVS key protection
with a configured eFuse key ID, relying on Flash Encryption to protect the key
material. Keep `KEY_DIR` outside the repository and back it up safely.

## References

- `docs/esp_doc/api-reference/peripherals/i2c.rst`
- `docs/esp_doc/api-reference/peripherals/gpio.rst`
- `docs/esp_doc/api-reference/system/freertos.rst`
- `docs/esp_doc/api-reference/system/esp_timer.rst`
- `docs/esp_doc/migration-guides/release-6.x/6.0/peripherals.rst`
- `main/CMakeLists.txt`
- `CMakeLists.txt`
- `sdkconfig`
