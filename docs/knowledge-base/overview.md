# AuraNode Knowledge Base — Overview

## Project overview

AuraNode is an ESP-IDF firmware project for an ESP32-C3-based environmental data node. It is intended to read CO₂, temperature, and humidity from a Sensirion SCD41 sensor and display the values on a 1.3" monochrome OLED screen. The SCD41 I²C driver and 5-second UART reader task are now implemented. The OLED home-page design has been approved; implementation is tracked in `docs/superpowers/specs/2026-07-02-oled-home-page-design.md`.

## Core directory tree

```
/home/hanyuan/esp/auranode/
├── CMakeLists.txt              # Top-level project; MINIMAL_BUILD ON, project name "auranode"
├── README.md                   # AuraNode project overview and build notes
├── CLAUDE.md                   # Project guidance and build notes
├── sdkconfig                   # Kconfig-generated config for ESP-IDF v6.0.2 / esp32c3
├── sdkconfig.ci                # CI defaults placeholder (currently empty)
├── pytest_auranode.py          # pytest-embedded tests for hello_world output
├── build/                      # Generated build artifacts
│   └── project_description.json
├── main/                       # Application component
│   ├── CMakeLists.txt          # Registers auranode_main.c; PRIV_REQUIRES spi_flash
│   └── auranode_main.c         # Current app_main() entry point
└── docs/                       # Reference material and this knowledge base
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

`app_main()` in `main/auranode_main.c` initializes the ESP-IDF I²C master bus on GPIO8 (SDA) and GPIO9 (SCL), creates a FreeRTOS task `scd41_reader_task`, and starts SCD41 periodic measurement. The task reads CO₂, temperature, and humidity every ~5 seconds and prints them to the console UART.

### Intended runtime

A FreeRTOS application started from `app_main()` periodically:

1. Initializes the ESP-IDF I2C master bus and attaches the SCD41 and OLED devices.
2. Starts SCD41 periodic measurement and waits for data-ready.
3. Reads CO₂, temperature, and humidity from the SCD41.
4. Renders the values on the 128×64 OLED display.
5. Repeat on a timer or in dedicated tasks.

Because `MINIMAL_BUILD` is enabled, every required ESP-IDF component (e.g. `esp_driver_i2c`, `esp_timer`) must be declared explicitly in `main/CMakeLists.txt` via `REQUIRES` or `PRIV_REQUIRES`.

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
