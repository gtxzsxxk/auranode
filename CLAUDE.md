# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project overview

AuraNode is an ESP-IDF firmware project for an ESP32-C3-based environmental data node. The goal is to read CO₂, temperature, and humidity from a Sensirion SCD41 sensor and display the values on a 1.3" OLED screen. The firmware also runs a Wi-Fi AP+STA manager, a gzipped single-page HTTPS web dashboard with a REST API, an mDNS responder, and an MQTT/HTTP telemetry uplink task. The SCD41 I²C driver, 5-second UART reader task, and SH1106 OLED home-page UI are implemented. The OLED home-page design is approved and documented in `docs/superpowers/specs/2026-07-02-oled-home-page-design.md`.

Hardware reference material lives under `docs/`:

- `docs/SCD40模块资料/` — SCD40/SCD41 datasheet and the SparkFun Arduino library archive.
- `docs/1.3寸OLED显示屏模块资料V2.0/` — 1.3" OLED schematics, datasheet, and example code for various MCUs.
- `docs/esp_doc/` — local copy of ESP-IDF documentation sources.

## Knowledge base

Structured reference summaries derived from the docs above are maintained under `docs/knowledge-base/`:

- `overview.md` — project purpose, directory tree, business logic.
- `hardware.md` — SCD40 and 1.3" OLED specifications, I²C protocols, commands, and init sequences.
- `architecture-and-apis.md` — ESP-IDF v6.0.2 build/runtime architecture, I²C master driver, GPIO, FreeRTOS, and timer APIs.
- `references.md` — source files, datasheets, and extracted example code used to build the knowledge base.

## Build environment

This project is built with **ESP-IDF v6.0.2** and targets **esp32c3**.

The ESP-IDF installation used for the existing build is at `/home/hanyuan/.espressif/v6.0.2/esp-idf`. Before running any build, flash, or test command you must activate the ESP-IDF environment:

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
```

(If the activation script is unavailable, fall back to `. /home/hanyuan/.espressif/v6.0.2/esp-idf/export.sh`.)

Then verify the target:

```bash
idf.py set-target esp32c3
```

The top-level `CMakeLists.txt` sets `MINIMAL_BUILD ON`, so only the components required by `main` and the bootloader are pulled into the build.

## Common commands

All commands assume the ESP-IDF environment has been sourced.

### Build

```bash
idf.py build
```

### Flash and monitor

Replace `PORT` with the actual serial port, e.g. `/dev/ttyUSB0`.

```bash
idf.py -p PORT flash
idf.py -p PORT monitor
idf.py -p PORT flash monitor
```

### Configuration

```bash
idf.py menuconfig
```

Project configuration is stored in `sdkconfig`. Continuous-integration defaults can be placed in `sdkconfig.ci`.

### Code style

C/H files are formatted with `clang-format` using the Linux Kernel Coding Style. Install the pre-commit hook once:

```bash
pip install pre-commit
pre-commit install
```

Run `pre-commit run --all-files` to lint the entire tree, or let the hook run automatically on `git commit`.

### Clean / full rebuild

```bash
idf.py fullclean
idf.py build
```

## Code architecture

The project follows the standard ESP-IDF component layout:

- `CMakeLists.txt` — project entry point; imports ESP-IDF and enables minimal build.
- `main/` — the application component.
  - `main/CMakeLists.txt` — registers `auranode_main.c`, `scd41.c`, `display.c`, `display_pages.c`, `sensor_state.c`, `lifecycle.c`, `wifi_manager.c`, `mdns_manager.c`, `nvs_config.c`, `system_commands.c`, `web_server.c`, `form_field.c`, `uplink_task.c`, `string_utils.c`, `cert_manager.c`, and `config_manager.c`; declares private dependencies (`spi_flash`) and `esp_driver_i2c`, `nixy4__u8g2`, `esp_timer`, `esp_wifi`, `esp_netif`, `esp_event`, `nvs_flash`, `mdns`, `efuse`, `esp_http_server`, `esp_https_server`, `esp_http_client`, `mqtt`, and `esp-tls`. It also configures `main/config/wifi_config.h.inc` into `main/config/generated_config.h` to supply build-time defaults such as `AP_DEFAULT_PASSWORD`.
  - `main/auranode_main.c` — current `app_main()` entry point; creates the I²C bus on GPIO8/9, the `scd41_reader_task`, the `display_task`, the WiFi manager, the HTTPS server, and the uplink task.
  - `main/scd41.h` / `main/scd41.c` — SCD41 I²C driver with CRC-8 and data parsing.
  - `main/display.h` / `main/display.c` — SH1106 OLED driver and page-rendering framework using u8g2; shares the I²C bus with SCD41.
  - `main/display_pages.c` — OLED page renderers for Home, Network, Setup, Data Link, and Sensor Error pages.
  - `main/sensor_state.c` / `main/sensor_state.h` — shared sensor data (`sensor_data_t`) and fault flag access. `sensor_state_init()` creates the mutex; `sensor_state_set_fault()` / `sensor_state_is_fault()` manage the fault indicator used by the reader task and the Sensor Error page.
  - `main/time_utils.h` — millisecond-resolution monotonic time helper (`time_ms()`).
  - `main/lifecycle.c` / `main/lifecycle.h` — boot-config vs. normal-run phase management and the 3-minute AP+STA bootstrap timer.
  - `main/wifi_manager.c` / `main/wifi_manager.h` — AP+STA WiFi setup, network-state bookkeeping, and RSSI retrieval.
  - `main/mdns_manager.c` / `main/mdns_manager.h` — mDNS responder setup.
  - `main/nvs_config.c` / `main/nvs_config.h` — NVS-backed configuration storage. Provides `auranode_config_t`.
  - `main/config_manager.c` / `main/config_manager.h` — per-device AP password generation and retrieval.
  - `main/cert_manager.c` / `main/cert_manager.h` — loads the HTTPS device certificate and private key embedded into the app binary at build time.
  - `main/system_commands.c` / `main/system_commands.h` — deferred command queue consumed by a dedicated task. Commands include reboot, factory reset, Wi-Fi AP stop, and Wi-Fi STA stop. The task stack is sized for Wi-Fi API calls.
  - `main/web_server.c` / `main/web_server.h` — gzipped single-page HTTPS dashboard (`GET /`), REST API (`/api/*`), session-based login with a mutex-protected session table, and rate limiting. Form-field parsing is delegated to `form_field.c`.
  - `main/uplink_task.c` / `main/uplink_task.h` — MQTT/HTTP telemetry uplink task. `uplink_task_start()` returns `esp_err_t`; CA-bundle load failure disables uplink but allows boot to continue. MQTT TLS is enabled automatically for ports 8883 and 443. HTTP(S) failures are categorized by response code or transport/TLS/DNS error; `4xx`/`TLS cert` errors retry at a fixed 60 s interval, while server/transport/DNS/TLS/unknown errors use exponential backoff. The last error text is shown on the OLED Data Link page while the internal state machine keeps its broad states (`Off`/`Disconnected`/`Connecting`/`Connected`). `uplink_state_name()` exposes the human-readable state text for the Data Link page.
  - `main/form_field.c` / `main/form_field.h` — small URL-encoded form-field tokenizer (`form_field_find`, `form_field_decode`, `form_field_len`) shared between the web server and host unit tests.
  - `tools/generate_device_cert.py`, `tools/build_ca_bundle.py` — build-time tooling for the device certificate and trusted CA bundle.
  - `tools/release_build.sh` — production release script that enables Secure Boot V2 and Flash Encryption.
- `sdkconfig` / `sdkconfig.ci` — Kconfig-generated project configuration.
- `build/` — generated build artifacts, including `compile_commands.json` and `project_description.json`.

Because `MINIMAL_BUILD` is enabled, any new driver component (e.g., a custom SCD40 or OLED component, or an ESP-IDF component such as `esp_driver_i2c`) must be added to `main/CMakeLists.txt` via `PRIV_REQUIRES` or `REQUIRES`; otherwise it will not be linked into the firmware.

The runtime architecture is a FreeRTOS application started from `app_main()`. The SCD41 reader runs in a dedicated FreeRTOS task that prints CO₂/T/RH to UART every ~5 seconds and notifies the display task on each new sample. The display task renders pages on a 128×64 SH1106 OLED using u8g2 over the same I²C master bus. A separate `uplink_task` publishes telemetry to an MQTT broker or HTTP/HTTPS endpoint, and a `web_server` serves a gzipped single-page HTTPS dashboard and REST API with session-based authentication.

### Naming and identity conventions

- The **AP SSID** (`auranode-XXXX`, derived from the factory MAC address) is the canonical device identifier. It is used for the WiFi AP name, mDNS hostname (`auranode-XXXX.local`), the OLED setup page, and any other place that needs a stable, hardware-derived name.
- **`uplink_device_name`** in `auranode_config_t` is reserved **only** for the MQTT/HTTP client ID. It is user-configurable via the web UI but does not affect AP SSID, mDNS hostname, or any other device identity.
- The default `uplink_device_name` matches the AP SSID for convenience, but changing it only changes the uplink client identifier.

## Important notes

- Target chip: **ESP32-C3** (RISC-V, single-core). Do not assume Xtensa features or dual-core APIs.
- The build directory is already populated from a previous build. Run `idf.py fullclean` if the target or `sdkconfig` changes substantially.
- The project name in `CMakeLists.txt` is `auranode`.
- The web server is HTTPS-only on port 443. There is no HTTP port. The device certificate and private key are generated at build time and embedded into the app binary; the CA bundle is embedded in the firmware image. Each production device is flashed with its own app binary.
- `thingsboard` uplink mode has been removed. Supported uplink modes are `none`, `mqtt`, and `http`.
- AP password = web admin password. An 8-character per-device AP password (four identical letters in the same case plus four random digits, e.g. `AAAA1234` or `cccc5678`) is generated at first boot and stored in NVS under `ap_password`.
- NVS encryption is enabled (`CONFIG_NVS_ENCRYPTION=y`). Development builds use `CONFIG_NVS_SEC_KEY_PROTECT_NONE` and register a minimal custom security scheme in `main/nvs_config.c` that derives per-device NVS encryption/tweak keys from the factory MAC address. Release builds use HMAC-based NVS key protection (eFuse block 0) via `sdkconfig.defaults.release` and `tools/release_build.sh`; release builds also enable Secure Boot V2 and Flash Encryption.
- Factory reset erases the entire `nvs` partition with `nvs_flash_erase_partition("nvs")`, wiping all user configuration. The HTTPS certificate and private key are not affected because they are embedded in the app binary.
- NVS keys used for persistent config: `uplink_dev_name` (was `device_name` in older firmware), `uplink_intval_s`, `wifi_ssid`, `wifi_pass`, `uplink_mode`, `mqtt_host`, `mqtt_port`, `mqtt_user`, `mqtt_pass`, `mqtt_topic`, `http_url`, `http_insec`, `ap_password`. The legacy ThingsBoard keys (`tb_host`, `tb_token`) are no longer used. On load, if `uplink_dev_name` is missing, the firmware opens a writable NVS handle, copies the value stored under the legacy key `device_name` to `uplink_dev_name`, commits the write, and propagates any error so the migration is not retried on every boot.
- The external `nixy4/u8g2` component (v0.1.4), `espressif/mdns`, and `espressif/mqtt` are declared in `main/idf_component.yml` and downloaded by the ESP-IDF Component Manager. The `nixy4/u8g2` component is missing `esp_driver_gpio` in its `REQUIRES`; after any operation that re-downloads managed components (`idf.py fullclean`, fresh clone, etc.), apply the local patch with `./tools/apply_u8g2_patch.sh` before building. `esp_driver_gpio` is therefore injected by the patched `nixy4__u8g2` component rather than declared directly in `main/CMakeLists.txt`.

## Knowledge base maintenance

Before committing any project change, review whether it modifies the project's knowledge base (domain concepts, APIs, data structures, hardware assumptions, or build/configuration behavior). If it does, update the corresponding sections in `docs/knowledge-base/` and `CLAUDE.md`.
