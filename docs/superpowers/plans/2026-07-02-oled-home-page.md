# OLED Home Page Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use
> `superpowers:subagent-driven-development` (recommended) or
> `superpowers:executing-plans` to implement this plan task-by-task. Steps use
> checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a SH1106 1.3" OLED display to AuraNode, driven by u8g2 over the
same I²C bus as the SCD41, and render the approved home-page UI.

**Architecture:** A dedicated FreeRTOS `display_task` receives sensor data from
`scd41_reader_task` via a mutex-protected shared structure and a task
notification. It computes a hysteresis-stabilized comfort rating and renders the
full frame buffer with u8g2.

**Tech Stack:** ESP-IDF v6.0.2, target esp32c3, u8g2 external component,
FreeRTOS, ESP-IDF I²C master driver.

## Global Constraints

- Target: **esp32c3** (RISC-V, single-core, `CONFIG_FREERTOS_UNICORE=y`).
- ESP-IDF version: **v6.0.2**.
- `MINIMAL_BUILD ON` — every component must be declared in
  `main/CMakeLists.txt` via `REQUIRES` or `PRIV_REQUIRES`.
- Coding style: **Linux Kernel Coding Style**, enforced by `clang-format` via
  the pre-commit hook.
- OLED: **SH1106**, 128×64, I²C address **0x3C**, shares the bus with SCD41
  (`0x62`).
- u8g2: added from Espressif Component Registry as external dependency.
- Home-page text is **English only**; comfort label is drawn **inside a box**.
- Comfort hysteresis band: **±50 ppm** around the 700/1000/1500 ppm thresholds.
- Thread safety: shared `sensor_data_t` protected by one FreeRTOS mutex.

## File Structure

```
main/
├── auranode_main.c          # modify: create display task, pass bus handle
├── scd41.c                  # modify: publish readings to shared data
├── scd41.h                  # no change
├── display.c                # create: u8g2 callbacks, init, task, renderer
├── display.h                # create: shared data, APIs, constants
├── wifi_icon.xbm            # create: 16×16 WiFi signal bars bitmap
├── battery_icon.xbm         # create: 16×16 charging battery bitmap
├── thermometer_icon.xbm     # create: 10×16 thermometer bitmap
├── droplet_icon.xbm         # create: 10×16 droplet bitmap
├── face_excellent.xbm       # create: 32×32 smiley bitmap
├── face_good.xbm            # create: 32×32 slight-smile bitmap
├── face_fair.xbm            # create: 32×32 neutral bitmap
├── face_poor.xbm            # create: 32×32 sad bitmap
├── CMakeLists.txt           # modify: add display.c and u8g2
└── idf_component.yml        # create: declare u8g2 dependency
```

## Notes on u8g2 I²C byte callback

u8g2's `U8X8_MSG_BYTE_END_TRANSMISSION` is the hook where we forward a complete
packet to ESP-IDF's `i2c_master_transmit`. For SH1106 I²C, the first byte of
each transaction is a control byte: `0x00` for commands, `0x40` for GDDRAM data.
u8g2 stores the current DC state (command = 0, data = 1) on the `U8X8_PIN_DC`
pin; read it with `u8x8_GetPinValue(u8x8, U8X8_PIN_DC)`. The callback buffers
bytes between `START_TRANSMISSION` and `END_TRANSMISSION`, prepends the control
byte, and transmits the whole block in one call.

---

### Task 1: Add u8g2 dependency and update build config

**Files:**
- Create: `main/idf_component.yml`
- Modify: `main/CMakeLists.txt`
- Test: `idf.py build` (will download u8g2 on first run)

**Interfaces:**
- Consumes: existing `esp_driver_i2c` in `main/CMakeLists.txt`.
- Produces: `u8g2` available to `main` component; build includes `display.c`.

- [ ] **Step 1: Declare u8g2 dependency**

Create `main/idf_component.yml`:

```yaml
dependencies:
  olikraus/u8g2: "^2.35.19"
```

- [ ] **Step 2: Update component registration**

Replace the contents of `main/CMakeLists.txt` with:

```cmake
idf_component_register(SRCS "auranode_main.c" "scd41.c" "display.c"
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_driver_i2c u8g2)
```

- [ ] **Step 3: Verify dependency resolution**

Run:

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py set-target esp32c3
idf.py reconfigure
```

Expected: `managed_components/olikraus__u8g2/` is created and the configure
step completes without errors.

- [ ] **Step 4: Commit**

```bash
git add main/idf_component.yml main/CMakeLists.txt
git commit -m "build: add u8g2 dependency and register display.c

Add u8g2 from Espressif Component Registry for SH1106 OLED support.
Register new display.c in main component and require u8g2.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 2: Create XBM icon bitmap files

**Files:**
- Create: `main/wifi_icon.xbm`
- Create: `main/battery_icon.xbm`
- Create: `main/thermometer_icon.xbm`
- Create: `main/droplet_icon.xbm`
- Create: `main/face_excellent.xbm`
- Create: `main/face_good.xbm`
- Create: `main/face_fair.xbm`
- Create: `main/face_poor.xbm`
- Test: `idf.py build` compiles all new files

**Interfaces:**
- Consumes: nothing.
- Produces: external bitmap symbols consumed by `display.c` via `#include`.

- [ ] **Step 1: Create WiFi icon**

Create `main/wifi_icon.xbm`:

```c
#define wifi_icon_width 16
#define wifi_icon_height 16
static unsigned char wifi_icon_bits[] = {
   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x1f,
   0xfc, 0x3f, 0x0f, 0xf0, 0xf3, 0xcf, 0xf8, 0x1f,
   0x1c, 0x38, 0xe6, 0x67, 0xf0, 0x0f, 0x38, 0x1c,
   0xc0, 0x03, 0xc0, 0x03, 0xc0, 0x03, 0x00, 0x00,
};
```

- [ ] **Step 2: Create battery icon**

Create `main/battery_icon.xbm`:

```c
#define battery_icon_width 16
#define battery_icon_height 16
static unsigned char battery_icon_bits[] = {
   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xfe, 0x3f,
   0x02, 0x20, 0x92, 0x24, 0x42, 0x22, 0x22, 0x21,
   0x92, 0x24, 0x42, 0x22, 0x22, 0x21, 0x02, 0x20,
   0xfe, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
```

- [ ] **Step 3: Create thermometer icon**

Create `main/thermometer_icon.xbm`:

```c
#define thermometer_icon_width 10
#define thermometer_icon_height 16
static unsigned char thermometer_icon_bits[] = {
   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x00,
   0x30, 0x00, 0x30, 0x00, 0x30, 0x00, 0x30, 0x00,
   0x30, 0x00, 0x30, 0x00, 0xfc, 0x00, 0x78, 0x00,
   0x78, 0x00, 0x78, 0x00, 0x78, 0x00, 0x78, 0x00,
};
```

- [ ] **Step 4: Create droplet icon**

Create `main/droplet_icon.xbm`:

```c
#define droplet_icon_width 10
#define droplet_icon_height 16
static unsigned char droplet_icon_bits[] = {
   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xfe, 0x01,
   0xfe, 0x01, 0xff, 0x03, 0xfe, 0x01, 0xfe, 0x01,
   0xfc, 0x00, 0x78, 0x00, 0x78, 0x00, 0x78, 0x00,
   0x78, 0x00, 0x78, 0x00, 0x00, 0x00, 0x00, 0x00,
};
```

- [ ] **Step 5: Create excellent face**

Create `main/face_excellent.xbm`:

```c
#define face_excellent_width 32
#define face_excellent_height 32
static unsigned char face_excellent_bits[] = {
   0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x1f, 0x00,
   0x00, 0x0f, 0xf0, 0x00, 0x80, 0x03, 0xc0, 0x01,
   0xc0, 0x00, 0x00, 0x03, 0x60, 0x00, 0x00, 0x06,
   0x30, 0x00, 0x00, 0x0c, 0x18, 0x00, 0x00, 0x18,
   0x0c, 0x00, 0x00, 0x30, 0x0c, 0x1e, 0x78, 0x30,
   0x04, 0x1e, 0x78, 0x20, 0x06, 0x1e, 0x78, 0x60,
   0x02, 0x1e, 0x78, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x02, 0x00, 0x00, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x02, 0x00, 0x00, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x02, 0x00, 0x00, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x06, 0x00, 0x00, 0x60, 0x04, 0x00, 0x00, 0x20,
   0x0c, 0x00, 0x00, 0x30, 0x0c, 0x02, 0x40, 0x30,
   0x18, 0x0e, 0x70, 0x18, 0x30, 0xfe, 0x7f, 0x0c,
   0x60, 0xfc, 0x3f, 0x06, 0xc0, 0xe0, 0x07, 0x03,
   0x80, 0x03, 0xc0, 0x01, 0x00, 0x0f, 0xf0, 0x00,
   0x00, 0xf8, 0x1f, 0x00, 0x00, 0x00, 0x00, 0x00,
};
```

- [ ] **Step 6: Create good face**

Create `main/face_good.xbm`:

```c
#define face_good_width 32
#define face_good_height 32
static unsigned char face_good_bits[] = {
   0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x1f, 0x00,
   0x00, 0x0f, 0xf0, 0x00, 0x80, 0x03, 0xc0, 0x01,
   0xc0, 0x00, 0x00, 0x03, 0x60, 0x00, 0x00, 0x06,
   0x30, 0x00, 0x00, 0x0c, 0x18, 0x00, 0x00, 0x18,
   0x0c, 0x00, 0x00, 0x30, 0x0c, 0x1e, 0x78, 0x30,
   0x04, 0x1e, 0x78, 0x20, 0x06, 0x1e, 0x78, 0x60,
   0x02, 0x1e, 0x78, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x02, 0x00, 0x00, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x02, 0x00, 0x00, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x02, 0x00, 0x00, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x06, 0x00, 0x00, 0x60, 0x04, 0x00, 0x00, 0x20,
   0x0c, 0x00, 0x00, 0x30, 0x0c, 0x00, 0x00, 0x30,
   0x18, 0x08, 0x10, 0x18, 0x30, 0xf8, 0x1f, 0x0c,
   0x60, 0xf8, 0x1f, 0x06, 0xc0, 0x00, 0x00, 0x03,
   0x80, 0x03, 0xc0, 0x01, 0x00, 0x0f, 0xf0, 0x00,
   0x00, 0xf8, 0x1f, 0x00, 0x00, 0x00, 0x00, 0x00,
};
```

- [ ] **Step 7: Create fair face**

Create `main/face_fair.xbm`:

```c
#define face_fair_width 32
#define face_fair_height 32
static unsigned char face_fair_bits[] = {
   0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x1f, 0x00,
   0x00, 0x0f, 0xf0, 0x00, 0x80, 0x03, 0xc0, 0x01,
   0xc0, 0x00, 0x00, 0x03, 0x60, 0x00, 0x00, 0x06,
   0x30, 0x00, 0x00, 0x0c, 0x18, 0x00, 0x00, 0x18,
   0x0c, 0x00, 0x00, 0x30, 0x0c, 0x1e, 0x78, 0x30,
   0x04, 0x1e, 0x78, 0x20, 0x06, 0x1e, 0x78, 0x60,
   0x02, 0x1e, 0x78, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x02, 0x00, 0x00, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x02, 0x00, 0x00, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x02, 0x00, 0x00, 0x40, 0x02, 0xfc, 0x3f, 0x40,
   0x06, 0xfc, 0x3f, 0x60, 0x04, 0x00, 0x00, 0x20,
   0x0c, 0x00, 0x00, 0x30, 0x0c, 0x00, 0x00, 0x30,
   0x18, 0x00, 0x00, 0x18, 0x30, 0x00, 0x00, 0x0c,
   0x60, 0x00, 0x00, 0x06, 0xc0, 0x00, 0x00, 0x03,
   0x80, 0x03, 0xc0, 0x01, 0x00, 0x0f, 0xf0, 0x00,
   0x00, 0xf8, 0x1f, 0x00, 0x00, 0x00, 0x00, 0x00,
};
```

- [ ] **Step 8: Create poor face**

Create `main/face_poor.xbm`:

```c
#define face_poor_width 32
#define face_poor_height 32
static unsigned char face_poor_bits[] = {
   0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x1f, 0x00,
   0x00, 0x0f, 0xf0, 0x00, 0x80, 0x03, 0xc0, 0x01,
   0xc0, 0x00, 0x00, 0x03, 0x60, 0x00, 0x00, 0x06,
   0x30, 0x00, 0x00, 0x0c, 0x18, 0x00, 0x00, 0x18,
   0x0c, 0x00, 0x00, 0x30, 0x0c, 0x1e, 0x78, 0x30,
   0x04, 0x1e, 0x78, 0x20, 0x06, 0x1e, 0x78, 0x60,
   0x02, 0x1e, 0x78, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x02, 0xe0, 0x07, 0x40, 0x02, 0xfc, 0x3f, 0x40,
   0x02, 0xfe, 0x7f, 0x40, 0x02, 0x0e, 0x70, 0x40,
   0x02, 0x02, 0x40, 0x40, 0x02, 0x00, 0x00, 0x40,
   0x06, 0x00, 0x00, 0x60, 0x04, 0x00, 0x00, 0x20,
   0x0c, 0x00, 0x00, 0x30, 0x0c, 0x00, 0x00, 0x30,
   0x18, 0x00, 0x00, 0x18, 0x30, 0x00, 0x00, 0x0c,
   0x60, 0x00, 0x00, 0x06, 0xc0, 0x00, 0x00, 0x03,
   0x80, 0x03, 0xc0, 0x01, 0x00, 0x0f, 0xf0, 0x00,
   0x00, 0xf8, 0x1f, 0x00, 0x00, 0x00, 0x00, 0x00,
};
```

- [ ] **Step 9: Verify build compiles bitmaps**

Run:

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py build
```

Expected: build succeeds (it may still fail later because `display.c` is not
written, but the XBM files compile).

- [ ] **Step 10: Commit**

```bash
git add main/*.xbm
git commit -m "feat: add XBM bitmaps for OLED home page icons

Add WiFi, battery, thermometer, droplet, and four comfort face bitmaps.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 3: Create display.h header

**Files:**
- Create: `main/display.h`
- Test: `idf.py build` still fails because `display.c` is missing, but
  `display.h` must be syntactically valid

**Interfaces:**
- Consumes: `driver/i2c_master.h`, FreeRTOS types.
- Produces: `sensor_data_t`, `air_quality_t`, `g_sensor_data`,
  `g_sensor_data_mutex`, `g_display_task_handle`, `display_init()`.

- [ ] **Step 1: Write display.h**

Create `main/display.h`:

```c
#ifndef DISPLAY_H
#define DISPLAY_H

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DISPLAY_TASK_STACK_SIZE 8192
#define DISPLAY_TASK_PRIORITY   4

#define OLED_I2C_ADDR 0x3C

/**
 * @brief Comfort/air-quality levels.
 */
typedef enum {
	AIR_EXCELLENT,
	AIR_GOOD,
	AIR_FAIR,
	AIR_POOR,
} air_quality_t;

/**
 * @brief Sensor data shared between SCD41 reader and display tasks.
 */
typedef struct {
	uint16_t co2_ppm;
	float temperature_c;
	float rh_pct;
	bool ready;
	TickType_t updated_at;
} sensor_data_t;

/* Shared state. Defined in display.c. */
extern sensor_data_t g_sensor_data;
extern SemaphoreHandle_t g_sensor_data_mutex;
extern TaskHandle_t g_display_task_handle;

/**
 * @brief Initialize u8g2 and the SH1106 OLED.
 *
 * Adds the OLED device to the existing I²C master bus.
 *
 * @param bus_handle Existing I²C master bus handle.
 * @return ESP_OK on success, or an error from i2c_master_bus_add_device / u8g2.
 */
esp_err_t display_init(i2c_master_bus_handle_t bus_handle);

/**
 * @brief FreeRTOS task entry point for the display renderer.
 *
 * @param pvParameters Unused (cast to NULL).
 */
void display_task(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* DISPLAY_H */
```

- [ ] **Step 2: Validate header syntax**

Run:

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py build
```

Expected: build fails on missing `display.c` symbols, but no errors parsing
`display.h`.

- [ ] **Step 3: Commit**

```bash
git add main/display.h
git commit -m "feat: add display.h with shared sensor data and APIs

Define sensor_data_t, air_quality_t, mutex, and display_init/display_task.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 4: Implement display.c — u8g2 callbacks and init

**Files:**
- Create: `main/display.c`
- Modify: `main/CMakeLists.txt` already registers it (from Task 1)
- Test: `idf.py build` succeeds; static init test in Task 9

**Interfaces:**
- Consumes: `display.h`, `u8g2.h`, `u8x8.h`, XBM bitmap files, ESP-IDF I²C.
- Produces: `display_init()` and `display_task()` implementations; OLED
  device handle used internally by u8g2 byte callback.

- [ ] **Step 1: Implement u8g2 callbacks and init**

Create `main/display.c` with the initial scaffold (render functions added in
later tasks):

```c
#include "display.h"

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "u8g2.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TAG "display"

#define U8G2_I2C_MAX_BUFFER 1024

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
	case U8X8_MSG_BYTE_START_TRANSMISSION:
		i2c_buffer_len = 0;
		break;
	case U8X8_MSG_BYTE_END_TRANSMISSION:
	{
		uint8_t control_byte =
		    (u8x8_GetPinValue(u8x8, U8X8_PIN_DC) == 0) ? 0x00 : 0x40;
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

static uint8_t u8x8_gpio_and_delay(u8x8_t *u8x8, uint8_t msg,
				   uint8_t arg_int, void *arg_ptr)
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

	esp_err_t err = i2c_master_bus_add_device(bus_handle, &dev_cfg,
						  &oled_dev_handle);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to add OLED device: %s",
			 esp_err_to_name(err));
		return err;
	}

	u8g2_Setup_sh1106_i2c_128x64_noname_f(
	    &u8g2, U8G2_R0, u8x8_byte_hw_i2c, u8x8_gpio_and_delay);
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

void display_task(void *pvParameters)
{
	(void)pvParameters;

	while (1) {
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
		ESP_LOGI(TAG, "Display task notified");
	}
}
```

- [ ] **Step 2: Verify build**

Run:

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py build
```

Expected: build succeeds (display_task is just a stub loop).

- [ ] **Step 3: Commit**

```bash
git add main/display.c
git commit -m "feat: add display.c with u8g2 init and I2C byte callback

Initialize SH1106 via u8g2 using ESP-IDF I2C master driver.
Set up shared sensor data mutex.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 5: Implement comfort rating algorithm

**Files:**
- Modify: `main/display.c`
- Test: `idf.py build` succeeds

**Interfaces:**
- Consumes: `sensor_data_t.co2_ppm`.
- Produces: `evaluate_air_quality(uint16_t co2_ppm)` returns `air_quality_t`.

- [ ] **Step 1: Add comfort evaluation function**

Insert into `main/display.c` before `display_task()`:

```c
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
```

- [ ] **Step 2: Build check**

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py build
```

Expected: build succeeds.

- [ ] **Step 3: Commit**

```bash
git add main/display.c
git commit -m "feat: add CO2 comfort rating with hysteresis

Implement four-level air quality evaluation with 50 ppm hysteresis band.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 6: Implement home page renderer

**Files:**
- Modify: `main/display.c` (add render function and update display_task)
- Create: `main/wifi_icon.xbm` etc. already exist from Task 2
- Test: build + static display test in Task 9

**Interfaces:**
- Consumes: `sensor_data_t`, XBM bitmaps, `evaluate_air_quality()`.
- Produces: `render_home_page(const sensor_data_t *)` draws the home page.

- [ ] **Step 1: Include XBM bitmaps and define layout constants**

At the top of `main/display.c`, after the u8g2 includes, add:

```c
#include "battery_icon.xbm"
#include "droplet_icon.xbm"
#include "face_excellent.xbm"
#include "face_fair.xbm"
#include "face_good.xbm"
#include "face_poor.xbm"
#include "thermometer_icon.xbm"
#include "wifi_icon.xbm"

#define FONT_LARGE u8g2_font_inb24_mn
#define FONT_MEDIUM u8g2_font_helvB12_tf
#define FONT_SMALL u8g2_font_6x12_tf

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
```

- [ ] **Step 2: Add helper to draw a boxed label**

Insert before `render_home_page()`:

```c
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
```

- [ ] **Step 3: Add page-indicator renderer**

Insert before `render_home_page()`:

```c
static void draw_page_dots(u8g2_t *u8g2, uint8_t x, uint8_t y,
			   uint8_t current, uint8_t total)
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
```

- [ ] **Step 4: Implement render_home_page**

Insert before `display_task()`:

```c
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
	u8g2_DrawXBM(&u8g2, 0, 50, thermometer_icon_width, thermometer_icon_height,
		     thermometer_icon_bits);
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
```

Note: use an ASCII apostrophe `'` for the degree symbol placeholder. u8g2's
`helvB12` font includes the degree sign at Unicode U+00B0, but `snprintf` with
`%.1f°C` requires a UTF-8 aware font. Start with `'` to avoid encoding issues;
a follow-up task can switch to a proper degree glyph once the font choice is
verified.

Note: the fixed coordinates above are tuned for a 3-digit CO₂ value. With
4-digit values (e.g. 1024 ppm) the large font may overlap the right-side
comfort box. If this happens on the real display, either shift the comfort box
to the right edge (`x = 128 - box_width - 2`), reduce the large font to
`u8g2_font_inb19_mn`, or scale the font dynamically based on
`strlen(buf)`.

- [ ] **Step 5: Wire render into display_task**

Replace the body of `display_task()` with:

```c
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
```

- [ ] **Step 6: Build check**

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py build
```

Expected: build succeeds.

- [ ] **Step 7: Commit**

```bash
git add main/display.c
git commit -m "feat: render OLED home page

Add layout drawing for CO2 value, comfort box+face, T/H icons,
divider, status icons, and page indicator.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 7: Wire display task into auranode_main.c

**Files:**
- Modify: `main/auranode_main.c`
- Test: build succeeds; task is created

**Interfaces:**
- Consumes: `display.h` (`display_init`, `display_task`,
  `DISPLAY_TASK_STACK_SIZE`, `DISPLAY_TASK_PRIORITY`).
- Produces: `app_main()` creates the display task after SCD41 init.

- [ ] **Step 1: Include display.h and add init/task creation**

Modify `main/auranode_main.c`:

```c
#include "display.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "scd41.h"
#include "sdkconfig.h"
```

After `scd41_init()` succeeds, add:

```c
	err = display_init(bus_handle);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to init display: %s", esp_err_to_name(err));
		i2c_del_master_bus(bus_handle);
		return;
	}

	BaseType_t display_task_created =
	    xTaskCreate(display_task, "display", DISPLAY_TASK_STACK_SIZE, NULL,
			DISPLAY_TASK_PRIORITY, &g_display_task_handle);
	if (display_task_created != pdPASS) {
		ESP_LOGE(TAG, "Failed to create display task");
		i2c_del_master_bus(bus_handle);
		return;
	}
```

- [ ] **Step 2: Build check**

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py build
```

Expected: build succeeds.

- [ ] **Step 3: Commit**

```bash
git add main/auranode_main.c
git commit -m "feat: create display task from app_main

Initialize OLED display and start display_task after SCD41 setup.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 8: Update scd41_reader_task to publish data

**Files:**
- Modify: `main/auranode_main.c` (where `scd41_reader_task` is defined)
- Test: build succeeds; UART shows data updates; display refreshes

**Interfaces:**
- Consumes: `display.h` (`g_sensor_data`, `g_sensor_data_mutex`,
  `g_display_task_handle`).
- Produces: updated shared sensor data + task notification.

- [ ] **Step 1: Publish successful readings**

In `scd41_reader_task()` inside `main/auranode_main.c` (which already includes
`display.h` from Task 7), replace the successful `printf` block:

```c
			if (err == ESP_OK) {
				printf("CO2: %u ppm, T: %.2f C, RH: %.2f %%\n",
				       co2_ppm, temperature_c, rh_pct);
				fflush(stdout);

				xSemaphoreTake(g_sensor_data_mutex,
					       portMAX_DELAY);
				g_sensor_data.co2_ppm = co2_ppm;
				g_sensor_data.temperature_c = temperature_c;
				g_sensor_data.rh_pct = rh_pct;
				g_sensor_data.ready = true;
				g_sensor_data.updated_at =
				    xTaskGetTickCount();
				xSemaphoreGive(g_sensor_data_mutex);

				if (g_display_task_handle != NULL) {
					xTaskNotifyGive(g_display_task_handle);
				}
			} else {
```

- [ ] **Step 2: Build check**

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py build
```

Expected: build succeeds.

- [ ] **Step 3: Commit**

```bash
git add main/auranode_main.c
git commit -m "feat: publish SCD41 readings to display task

Share sensor data under mutex and notify display task on each sample.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 9: Build and static display test

**Files:**
- All modified above.
- Test: `idf.py build` + `idf.py -p /dev/ttyUSB0 flash monitor`

**Interfaces:**
- Consumes: complete firmware.
- Produces: verified build and observed boot output.

- [ ] **Step 1: Full build**

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py fullclean
idf.py set-target esp32c3
idf.py build
```

Expected: build completes with no errors and links u8g2.

- [ ] **Step 2: Flash and monitor**

Replace `/dev/ttyUSB0` with the actual port:

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py -p /dev/ttyUSB0 flash monitor
```

Expected UART log:

```text
I (xxxx) auranode: AuraNode starting
I (xxxx) display: Display task notified
I (xxxx) display: Display task notified
...
CO2: 568 ppm, T: 24.60 C, RH: 45.00 %
```

Expected OLED: home page renders with the layout from the approved reference
image. The very first frame may show all-zero sensor data until the first SCD41
sample arrives (~6 s after boot).

- [ ] **Step 3: Commit any final fixes**

If any coordinate/font adjustments were needed on real hardware, commit them
with a message like:

```bash
git add main/display.c
git commit -m "fix: adjust home page layout for 128x64 readability

Tweak icon positions and font sizes after testing on real SH1106.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 10: Runtime integration and hysteresis test

**Files:**
- All modified above.
- Test: manual/runtime tests on hardware

**Interfaces:**
- Consumes: complete firmware with real SCD41 and OLED.
- Produces: verified hysteresis behavior and graceful degradation.

- [ ] **Step 1: Verify refresh timing**

Watch the screen and UART for ~30 s. Confirm:

- Screen updates shortly after each `CO2: ...` UART line.
- Update interval is ~5 s, matching SCD41 periodic measurement.

- [ ] **Step 2: Hysteresis flicker test**

Create a condition where CO₂ fluctuates around a threshold (e.g., blow gently
near the sensor to push it past 700 ppm, then let it settle). Confirm:

- Icon does not toggle more than once within a 50 ppm band.
- Once it toggles, it does not toggle back until the 50 ppm dead band is
  crossed.

- [ ] **Step 3: Sensor disconnect test**

With the firmware running, temporarily disconnect the SCD41 SDA line.
Confirm:

- UART shows SCD41 read errors.
- The display keeps the last valid reading or shows `--`.
- The system does not crash or reboot.

Reconnect SDA and confirm normal operation resumes.

- [ ] **Step 4: Final commit**

If any code changes resulted from the tests, commit them. Otherwise tag the
last commit as the verified state:

```bash
git tag -a oled-home-page-v1.0 -m "OLED home page implemented and tested"
```

---

## Self-Review Checklist

- **Spec coverage:**
  - u8g2 external component ✅ Task 1
  - SH1106 init over shared I²C bus ✅ Task 4
  - Dedicated display task ✅ Tasks 4, 7
  - Mutex-protected shared data ✅ Tasks 3, 4, 8
  - Task notification from SCD41 reader ✅ Task 8
  - Home-page layout matching reference image ✅ Task 6
  - English-only boxed comfort labels ✅ Task 6
  - 50 ppm hysteresis ✅ Task 5
  - WiFi/battery/page indicator/status icons ✅ Tasks 2, 6
  - Error handling / graceful degradation ✅ Tasks 4, 10
  - Build/runtime verification ✅ Tasks 9, 10
- **Placeholder scan:** no TBD, TODO, "fill in", or "similar to" steps.
- **Type consistency:** `sensor_data_t`, `air_quality_t`, `display_init()`,
  `display_task()`, and global handles match between `display.h`,
  `display.c`, `auranode_main.c`, and `scd41.c`.
