# AuraNode OLED Home Page Design

**Date:** 2026-07-02  
**Topic:** SH1106 1.3" OLED driver, u8g2 integration, and home-page UI  
**Status:** Approved

## 1. Goal

Add a 128×64 monochrome OLED display to AuraNode, driven by the u8g2 library over
the same I²C bus as the SCD41. The first deliverable is a full-screen **home
page** that shows CO₂ concentration, temperature, humidity, comfort rating, WiFi
status, battery status, and a page indicator.

## 2. Architecture

We use **Approach A: dedicated display task + shared data structure + mutex**.

```text
┌─────────────────────┐         notify          ┌─────────────────────┐
│  scd41_reader_task  │────────────────────────▶│    display_task     │
│  (priority 5)       │                         │    (priority 4)     │
└─────────────────────┘                         └─────────────────────┘
         │                                                 │
         │ writes sensor_data_t                            │ reads sensor_data_t
         │ under mutex                                     │ under mutex
         ▼                                                 ▼
┌─────────────────────┐                         ┌─────────────────────┐
│  g_sensor_data      │◀───────────────────────▶│  local copy         │
│  + g_sensor_data_   │        mutex            │  render & sendBuffer│
│    mutex            │                         │                     │
└─────────────────────┘                         └─────────────────────┘
                                                          │
                                                          ▼
                                                 ┌─────────────────────┐
                                                 │   SH1106 OLED       │
                                                 │   (I2C 0x3C)        │
                                                 └─────────────────────┘
```

- `scd41_reader_task` reads the sensor every ~5 s, updates the shared
  `sensor_data_t`, and notifies `display_task`.
- `display_task` blocks on `ulTaskNotifyTake`, copies the data locally, computes
  the comfort level with hysteresis, renders the full frame buffer with u8g2,
  and sends it to the OLED.
- Both devices share one I²C master bus; the I²C driver serializes transactions.

## 3. Component integration

### 3.1 u8g2 dependency

u8g2 is not bundled with ESP-IDF v6.0.2. Add it from the Espressif Component
Registry:

```bash
idf.py add-dependency "olikraus/u8g2^2.35.19"
```

This generates `main/idf_component.yml`:

```yaml
dependencies:
  olikraus/u8g2: "^2.35.19"
```

Update `main/CMakeLists.txt`:

```cmake
idf_component_register(SRCS "auranode_main.c" "scd41.c" "display.c"
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_driver_i2c u8g2)
```

### 3.2 u8g2 setup for SH1106

```c
#include "u8g2.h"

static u8g2_t u8g2;

void display_init(i2c_master_bus_handle_t bus_handle)
{
    u8g2_Setup_sh1106_i2c_128x64_noname_f(
        &u8g2, U8G2_R0,
        u8x8_byte_hw_i2c,
        u8x8_gpio_and_delay);
    u8g2_InitDisplay(&u8g2);
    u8g2_SetPowerSave(&u8g2, 0);
    u8g2_ClearBuffer(&u8g2);
}
```

`u8x8_byte_hw_i2c` forwards u8g2's I²C traffic to ESP-IDF's
`i2c_master_transmit`, reusing the existing bus handle. The OLED slave address
is **0x3C**.

## 4. Home page UI layout

The layout matches the approved reference image (`image.png`) as closely as a
monochrome 128×64 screen allows.

```text
┌────────────────────────────────────────┐
│ 📶              [🔋 charging]          │  status bar
│                                        │
│ CO₂  568              ┌──────────┐     │
│                      │ EXCELLENT │     │  comfort box
│       ppm            └──────────┘     │
│                          😊            │
│────────────────────────────────────────│  divider
│ 🌡️ 24.6℃  |  💧 45%         ● ○ ○ ○  │  bottom bar
└────────────────────────────────────────┘
```

Elements:

| Element | Position | Notes |
|---|---|---|
| WiFi icon | top-left | Fixed to the connected/signal-bars icon from the reference image until real WiFi status is implemented |
| Battery icon | top-right | Fixed to charging-battery icon |
| `CO₂` label | left of value | small label |
| CO₂ value | center, dominant | largest font, e.g. 30–36 px tall |
| `ppm` | right of value | small unit |
| Comfort text | right side | boxed label: `EXCELLENT`, `GOOD`, `FAIR`, `POOR` |
| Comfort icon | below text box | 32×32 XBM smiley / neutral / sad face |
| Divider line | horizontal | separates main value from bottom bar |
| Temperature | bottom-left | thermometer icon + `24.6℃` |
| Humidity | bottom-center | droplet icon + `45%` |
| Page dots | bottom-right | 4 dots, first filled: `● ○ ○ ○` |

All text is **English only**. The comfort label **must be drawn inside a box**.
Colors from the reference image are not reproducible on a monochrome OLED and
will be rendered as white-on-black.

## 5. Comfort rating algorithm with hysteresis

Four levels, 50 ppm hysteresis band:

| Level | Range | Up threshold | Down threshold |
|---|---|---|---|
| `EXCELLENT` | ≤ 700 ppm | > 750 ppm | — |
| `GOOD` | 701–1000 ppm | > 1050 ppm | < 650 ppm |
| `FAIR` | 1001–1500 ppm | > 1550 ppm | < 950 ppm |
| `POOR` | > 1500 ppm | — | < 1450 ppm |

Implementation in `display.c`:

```c
typedef enum {
    AIR_EXCELLENT,
    AIR_GOOD,
    AIR_FAIR,
    AIR_POOR,
} air_quality_t;

static air_quality_t current_quality = AIR_EXCELLENT;

static air_quality_t evaluate_air_quality(uint16_t co2_ppm)
{
    static const uint16_t thresholds[] = {700, 1000, 1500};
    static const uint16_t hysteresis = 50;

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

Mapping to label and icon:

| Level | Label | Icon |
|---|---|---|
| `AIR_EXCELLENT` | `EXCELLENT` | smiley face |
| `AIR_GOOD` | `GOOD` | slight-smile face |
| `AIR_FAIR` | `FAIR` | neutral face |
| `AIR_POOR` | `POOR` | sad face |

## 6. Thread safety

Shared data type:

```c
typedef struct {
    uint16_t co2_ppm;
    float temperature_c;
    float rh_pct;
    bool ready;
    TickType_t updated_at;
} sensor_data_t;
```

Protection:

- One `SemaphoreHandle_t` mutex guards `g_sensor_data`.
- Producer holds the mutex only while writing; releases it before notifying.
- Consumer copies the structure to a stack-local variable while holding the
  mutex, then releases it before rendering.
- Comfort level state is a `static` variable inside `display_task`, so no
  cross-task access.

## 7. Error handling

| Scenario | Behavior |
|---|---|
| SCD41 not ready | Display keeps last valid value or shows `-- ppm` until first sample |
| SCD41 read fails | Log error, screen unchanged or shows stale-value hint |
| OLED / u8g2 init fails | Return `ESP_ERR_...`, do not create display task; SCD41 still runs |
| Single `sendBuffer()` fails | Log error, retry on next notification |
| I²C bus conflict | ESP-IDF driver serializes; u8g2 and SCD41 never access simultaneously from different tasks because display task finishes before next SCD41 sample |

## 8. File structure

```
main/
├── auranode_main.c          # I²C bus, SCD41, display task creation
├── scd41.c / scd41.h        # existing SCD41 driver
├── display.c / display.h    # new: UI task, rendering, shared data
├── wifi_icon.xbm            # WiFi status bitmap
├── battery_icon.xbm         # battery/charging bitmap
├── face_excellent.xbm       # smiley bitmap
├── face_good.xbm            # slight-smile bitmap
├── face_fair.xbm            # neutral bitmap
├── face_poor.xbm            # sad bitmap
└── CMakeLists.txt           # add u8g2 to REQUIRES
```

## 9. Verification plan

1. `idf.py build` succeeds and downloads/links u8g2.
2. Power-on I²C probe detects SCD41 at `0x62` and OLED at `0x3C`.
3. Static splash/frame rendered at startup proves OLED and u8g2 init.
4. UART log and screen update together every ~5 s.
5. Hysteresis tested by fluctuating CO₂ around 700/1000/1500 ppm; icon must
   not flicker within ±50 ppm.
6. Disconnect SCD41 SDA: screen shows `--` or keeps old value, system stable.

## 10. Future expansion

- Auto page rotation: home page 14 s, other pages 2 s, total 4 pages.
- WiFi status: replace fixed icon with real connection/rssi state.
- Battery status: replace fixed charging icon with real voltage/percentage.
- Chinese labels: if added later, require Chinese font glyph subsetting to save
  flash.

## 11. References

- `docs/knowledge-base/hardware.md` — OLED I²C protocol and init sequence.
- `docs/knowledge-base/architecture-and-apis.md` — ESP-IDF I²C master driver
  and FreeRTOS patterns.
- `docs/1.3寸OLED显示屏模块资料V2.0/` — module datasheets and example code.
- `docs/superpowers/specs/oled-home-page-reference.png` — approved home page visual reference.
