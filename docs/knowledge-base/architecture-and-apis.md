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
        .allow_pd = false,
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

Use GPIO for any reset/power-control lines (e.g. OLED RES#, sensor power switch). The I2C driver configures SCL/SDA internally when the pins are passed in `i2c_master_bus_config_t`.

## FreeRTOS patterns

- `xTaskCreate(...)` for long-running tasks.
- `vTaskDelay(pdMS_TO_TICKS(ms))` for delays.
- Do not call `vTaskStartScheduler`; it is already running.
- Built-in tasks: idle, `Tmr Svc`, `main`, `esp_timer`.
- `esp_timer` task runs at priority 22 by default; `main` at priority 1.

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
idf_component_register(SRCS "auranode_main.c"
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_driver_i2c esp_timer)
```

(Adjust based on the actual implementation.)

## OLED display driver

For the 1.3" SH1106 OLED, we use **u8g2** as an external component from the
Espressif Component Registry:

```bash
idf.py add-dependency "olikraus/u8g2^2.35.19"
```

Then add `u8g2` to `REQUIRES` in `main/CMakeLists.txt`:

```cmake
REQUIRES esp_driver_i2c u8g2
```

u8g2 setup for the 128×64 SH1106 module:

```c
#include "u8g2.h"

static u8g2_t u8g2;

u8g2_Setup_sh1106_i2c_128x64_noname_f(
    &u8g2, U8G2_R0,
    u8x8_byte_hw_i2c,
    u8x8_gpio_and_delay);
u8g2_InitDisplay(&u8g2);
u8g2_SetPowerSave(&u8g2, 0);
```

The byte-level callback `u8x8_byte_hw_i2c` forwards u8g2 transactions to
ESP-IDF's `i2c_master_transmit`, reusing the same bus handle already created for
the SCD41. The OLED slave address is `0x3C`.

ESP-IDF v6.0.2 also bundles `esp_lcd` with a native SSD1306 panel driver, but it
does not support SH1106 out of the box. See the full home-page design spec at
`docs/superpowers/specs/2026-07-02-oled-home-page-design.md`.

## References

- `docs/esp_doc/api-reference/peripherals/i2c.rst`
- `docs/esp_doc/api-reference/peripherals/gpio.rst`
- `docs/esp_doc/api-reference/system/freertos.rst`
- `docs/esp_doc/api-reference/system/esp_timer.rst`
- `docs/esp_doc/migration-guides/release-6.x/6.0/peripherals.rst`
- `main/CMakeLists.txt`
- `CMakeLists.txt`
- `sdkconfig`
