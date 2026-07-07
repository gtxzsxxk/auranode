# AuraNode Knowledge Base — Overview

## Project overview

AuraNode is an ESP-IDF firmware project for an ESP32-C3-based environmental data node. It is intended to read CO₂, temperature, and humidity from a Sensirion SCD41 sensor and display the values on a 1.3" monochrome OLED screen. The firmware also runs a Wi-Fi AP+STA manager, a gzipped single-page web dashboard with a REST API, an mDNS responder, and an MQTT/HTTP telemetry uplink task. The SCD41 I²C driver, 5-second UART reader task, and SH1106 OLED home-page UI are implemented. The OLED home-page design is documented in `docs/superpowers/specs/2026-07-02-oled-home-page-design.md`.

## Core directory tree

```
/home/hanyuan/esp/auranode/
├── CMakeLists.txt              # Top-level project; MINIMAL_BUILD ON, project name "auranode"
├── README.md                   # Bilingual user manual (Chinese/English)
├── BUILD_INSTALL.md            # Build, flash, and install instructions for developers
├── CLAUDE.md                   # Project guidance and build notes
├── sdkconfig                   # Kconfig-generated config for ESP-IDF v6.0.2 / esp32c3
├── sdkconfig.ci                # CI defaults placeholder (currently empty)
├── build/                      # Generated build artifacts
│   └── project_description.json
├── main/                       # Application component
│   ├── CMakeLists.txt          # Registers auranode_main.c, scd41.c, display.c, display_pages.c, lifecycle.c, wifi_manager.c, mdns_manager.c, nvs_config.c, system_commands.c, web_server.c, uplink_task.c, string_utils.c; REQUIRES esp_driver_i2c, nixy4__u8g2, esp_timer, esp_wifi, esp_netif, esp_event, nvs_flash, mdns, efuse, esp_http_server, mqtt; configures wifi_config.h.inc into generated_config.h
│   ├── idf_component.yml       # Component-manager manifest (nixy4/u8g2, espressif/mdns, espressif/mqtt)
│   ├── config/                 # Build-time config template and generated header
│   │   ├── wifi_config.h.inc   # CMake template for generated_config.h
│   │   └── generated_config.h  # Generated header with AP_DEFAULT_PASSWORD
│   ├── auranode_main.c         # app_main() entry point; creates I2C bus, tasks, WiFi manager, HTTP server, and uplink task
│   ├── scd41.h / scd41.c       # SCD41 I2C driver
│   ├── display.h / display.c   # SH1106 OLED driver and page renderer
│   ├── display_pages.c         # OLED page renderers
│   ├── string_utils.h / string_utils.c  # UTF-8 / basic-Latin helpers for safe OLED rendering
│   ├── lifecycle.c / lifecycle.h
│   ├── wifi_manager.c / wifi_manager.h
│   ├── mdns_manager.c / mdns_manager.h
│   ├── nvs_config.c / nvs_config.h
│   ├── system_commands.c / system_commands.h
│   ├── web_server.c / web_server.h
│   ├── uplink_task.c / uplink_task.h
│   └── *.xbm                   # Home page icon bitmaps (WiFi, battery, thermometer, droplet)
├── patches/                    # Local patches for managed components
│   └── nixy4__u8g2-esp_driver_gpio.patch  # Fix missing esp_driver_gpio requirement in nixy4/u8g2 v0.1.4
└── docs/
    ├── SCD40模块资料/
    │   ├── SCD40_SCD41_Datasheet.pdf
    │   └── SparkFun_SCD4x_Arduino_Library.rar
    ├── 1.3寸OLED显示屏模块资料V2.0/
    │   ├── 数据手册/
    │   ├── 原理图/
    │   └── 测试程序/           # MCU example archives (I2C and SPI)
    ├── esp_doc/                # Local ESP-IDF v6.x Programming Guide sources
    └── knowledge-base/         # This knowledge base
```

## Business logic summary

### Current state

`app_main()` in `main/auranode_main.c` initializes the ESP-IDF I²C master bus on GPIO8 (SDA) and GPIO9 (SCL), adds the SCD41 and OLED devices, starts the WiFi manager in AP+STA mode, starts the HTTP server, and creates the uplink task. The FreeRTOS tasks are:

- `scd41_reader_task` starts SCD41 periodic measurement, reads CO₂/temperature/humidity every ~5 seconds, prints them to UART, and copies them into a mutex-protected `sensor_data_t` shared with the display task.
- `display_task` renders Home, Network, Setup, Data Link, and Sensor Error pages on a 128×64 SH1106 OLED using u8g2.
- `uplink_task` connects to the configured MQTT broker or HTTP endpoint and publishes telemetry with exponential-backoff reconnection.

`lifecycle.c` manages the boot-config vs. normal-run phase and starts a 3-minute one-shot timer on boot. If no AP client connects and no STA connection succeeds before the timer expires, the AP+STA interface is stopped and the device moves to normal-run phase. The web server validates the lengths of form fields before saving configuration to NVS.

The device has a fixed hardware-derived identity: the AP SSID is `auranode-XXXX` (last two bytes of the factory MAC) and is used as the mDNS hostname and on the setup page. The separate `uplink_device_name` config field is used only as the MQTT/HTTP client ID and is configurable via the web UI; it does not affect AP SSID, mDNS hostname, or any other device identity.

Because `MINIMAL_BUILD` is enabled, every required ESP-IDF component (e.g. `esp_driver_i2c`, `esp_timer`, `mqtt`) and the external `nixy4__u8g2` component must be declared explicitly in `main/CMakeLists.txt` via `REQUIRES` or `PRIV_REQUIRES`. `esp_driver_gpio` is injected by the patched `nixy4__u8g2` component rather than declared directly. After re-downloading managed components, run `./tools/apply_u8g2_patch.sh` to fix the missing `esp_driver_gpio` requirement in `nixy4/u8g2` v0.1.4.

## Build quick reference

Activate the ESP-IDF v6.0.2 environment before any build, flash, or test command:

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py set-target esp32c3
idf.py build
```

See `CLAUDE.md` for full build, flash, and test instructions.

## References

- `CLAUDE.md` — project guidance, build commands, target notes.
- `main/auranode_main.c` — current `app_main()`.
- `main/CMakeLists.txt` — component registration and dependencies.
- `CMakeLists.txt` — top-level project configuration.
- `sdkconfig` — generated project configuration.
