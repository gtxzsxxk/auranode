# AuraNode Knowledge Base — Hardware Reference

## Sensirion SCD40 / SCD41 CO₂ sensor

### Overview

The SCD4x is a miniature photoacoustic CO₂ sensor with an integrated humidity/temperature sensor. It provides the three environmental values AuraNode will display: CO₂ concentration (ppm), temperature (°C), and relative humidity (%RH). Communication is I²C-only.

### Electrical / interface

- Power supply: 2.4 V – 5.5 V.
- I²C slave address (7-bit): `0x62`.
- I²C speed: standard mode, up to 100 kHz.
- Power-up time to idle state: up to 1000 ms.
- Peak current during measurement can reach ~200 mA; use a low-noise regulator and proper decoupling.

### Command protocol

Commands are 16-bit values sent MSB-first. Arguments are also sent MSB-first and are followed by an 8-bit CRC computed over the argument bytes only. Plain command writes have no CRC.

### Key command codes

| Command | Code | Exec. time | Notes |
|---|---|---|---|
| `start_periodic_measurement` | `0x21B1` | — | Start continuous measurements |
| `read_measurement` | `0xEC05` | 1 ms | Read CO₂/T/RH (9 bytes) |
| `stop_periodic_measurement` | `0x3F86` | 500 ms | Must stop before config changes |
| `get_data_ready_status` | `0xE4B8` | 1 ms | Poll before reading |
| `set_temperature_offset` | `0x241D` | 1 ms | Requires stopped measurement |
| `set_sensor_altitude` | `0x2427` | 1 ms | Requires stopped measurement |
| `set_ambient_pressure` | `0xE000` | 1 ms | Can be set during periodic measurement |
| `perform_forced_recalibration` | `0x362F` | 400 ms | One-point calibration |
| `set_automatic_self_calibration_enabled` | `0x2416` | 1 ms | Enable/disable ASC |
| `start_low_power_periodic_measurement` | `0x21AC` | — | ~30 s update interval |
| `persist_settings` | `0x3615` | 800 ms | Save RAM config to EEPROM |
| `get_serial_number` | `0x3682` | 1 ms | Read 48-bit serial number |
| `perform_self_test` | `0x3639` | 10 s | Built-in self test |
| `perform_factory_reset` | `0x3632` | 1200 ms | Clears EEPROM config/history |
| `reinit` | `0x3646` | 20 ms | Reinitialize |
| `measure_single_shot` (SCD41 only) | `0x219D` | 5000 ms | Single CO₂/T/RH sample |
| `measure_single_shot_rht_only` (SCD41 only) | `0x2196` | 50 ms | Single T/RH sample |

### Measurement data format

`read_measurement` returns 9 bytes:

- Bytes 0–1: CO₂ (MSB-first), CRC in byte 2. `CO2[ppm] = word[0]`.
- Bytes 3–4: temperature, CRC in byte 5. `T[°C] = -45 + 175 * word[1] / 65536`.
- Bytes 6–7: relative humidity, CRC in byte 8. `RH[%] = 100 * word[2] / 65536`.

### CRC

CRC-8, polynomial `0x31` (x⁸ + x⁵ + x⁴ + 1), init `0xFF`, no reflection, final XOR `0x00`. Computed over each 16-bit word, not the command code.

### Initialization sequence

When starting from a fresh power-up:

1. Wait up to **1000 ms** for the SCD4x to reach idle state.
2. Send `stop_periodic_measurement` and wait **500 ms** for the command to complete. This ensures the sensor is idle even if periodic measurements were already running.
3. Send `start_periodic_measurement`.
4. Poll `get_data_ready_status` every 100 ms; when ready, read 9 bytes with `read_measurement`.

The SparkFun SCD4x Arduino Library uses the same stop-before-start pattern in its `begin()` method.

- **ASC** (automatic self-calibration) is enabled by default. It assumes the sensor sees ~400 ppm CO₂ at least once per week.
- **FRC** (forced recalibration) performs a one-point calibration against a known reference gas.
- `persist_settings` writes configuration to EEPROM (limited to ≤ 2000 writes).

## 1.3" OLED display module

### Overview

- Module type: 1.3" passive-matrix monochrome white OLED.
- Part IDs: ZJY-2864KSWLG01 / QG-2864KSWLG01.
- Resolution: 128 × 64 pixels.
- Controller: vendor documentation is mixed. The module spec lists **SSD1306**, the separate driver IC datasheet describes **SH1106**, and vendor example code treats it as SSD1306/SH1106-compatible.
- Interface: I²C (also supports SPI on some module variants).

### I²C interface

- 7-bit slave address: `0x3C` (SA0 tied low) or `0x3D` (SA0 tied high).
- Vendor code typically uses the 8-bit write address `0x78` (i.e. `0x3C << 1`).
- Module pins: GND, VCC (3.3 V / 5 V tolerant through on-board regulator), SCL, SDA.
- On-board 4.7 kΩ pull-ups on SCL/SDA.

### I²C transaction format

Every command or data byte is wrapped in an I²C frame:

```
START → slave address (0x78) → control byte → payload byte(s) → STOP
```

- Control byte `0x00` = command.
- Control byte `0x40` = RAM data.

### Key commands

| Command | Value | Description |
|---|---|---|
| Display OFF | `0xAE` | |
| Display ON | `0xAF` | |
| Segment re-map | `0xA1` | |
| COM scan reverse | `0xC8` | |
| Normal display | `0xA6` | |
| Inverse display | `0xA7` | |
| Set contrast | `0x81` + value | |
| Set multiplex ratio | `0xA8` + `0x3F` | 1/64 duty |
| Set display start line | `0x40` .. `0x7F` | |
| Set page address | `0xB0` .. `0xB7` | Pages 0–7 |
| Set column low nibble | `0x00` .. `0x0F` | |
| Set column high nibble | `0x10` .. `0x1F` | |
| Set COM pins config | `0xDA` + `0x12` | |
| Set charge pump | `0x8D` / `0xAD` + enable byte | |
| Set oscillator divider | `0xD5` + `0x80` | |
| Set pre-charge period | `0xD9` + `0x1F`/`0x22` | |
| Set VCOMH | `0xDB` + `0x40` | |
| Set display offset | `0xD3` + `0x00` | |

### Initialization sequence (128×64 I²C, charge pump enabled)

```text
0xAE          // display off
0x02, 0x10    // low/high column address
0x40          // start line
0xB0          // page address
0x81, 0xFF    // contrast max
0xA1          // segment remap
0xA6          // normal display
0xA8, 0x3F    // multiplex 1/64
0xAD, 0x8B    // charge pump enable, internal VCC
0x33          // pump voltage 9 V
0xC8          // COM scan reverse
0xD3, 0x00    // display offset 0
0xD5, 0x80    // oscillator division
0xD8, 0x05    // area color mode off
0xD9, 0x1F    // pre-charge period
0xDA, 0x12    // COM pin config
0xDB, 0x40    // VCOMH
0xAF          // display on
```

### Frame buffer layout

- Display RAM is 128 columns × 64 rows, organized as 8 pages × 128 bytes.
- Each byte controls 8 vertical pixels (bit 0 = top pixel of the byte).
- To update the screen, set the page and column address, then stream bytes with control byte `0x40`.
- The column address auto-increments after each byte.

### Setting the cursor

```text
page    = 0xB0 + page_index       // 0..7
col_low = 0x00 | (x & 0x0F)
col_hi  = 0x10 | (x >> 4)
```

Send these as commands, then stream data bytes.

### Font / 取模 notes

- The vendor 取模方法 document describes using `PCtoLCD2002.exe` to generate bitmap and Chinese-character glyph arrays.
- Example code provides font arrays such as `F6x8[]`, `F8X16[]`, and `Hzk[]` in `oledfont.h`.

## References

- `docs/SCD40模块资料/SCD40_SCD41_Datasheet.pdf`
- `docs/SCD40模块资料/SparkFun_SCD4x_Arduino_Library.rar` → extracted to `/tmp/temp_docs_auranode/SparkFun_SCD4x_Arduino_Library/`
- `docs/1.3寸OLED显示屏模块资料V2.0/数据手册/1.30-SPEC ZJY-2864KSWLG01 VER A.pdf`
- `docs/1.3寸OLED显示屏模块资料V2.0/数据手册/中景园电子1.3OLED显示屏_驱动芯片手册.pdf`
- `docs/1.3寸OLED显示屏模块资料V2.0/原理图/中景园电子1.3OLED显示屏IIC接口原理图.pdf`
- `docs/1.3寸OLED显示屏模块资料V2.0/原理图/取模方法.pdf`
- Extracted I2C examples under `/tmp/temp_docs_auranode/` (STM32F103ZET6_IIC, C51 IIC, Arduino IIC).
