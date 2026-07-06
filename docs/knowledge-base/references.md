# AuraNode Knowledge Base — References

This file lists the original documentation, archives, and extracted code used to build the knowledge base.

## Project source and configuration

- `README.md`
- `CLAUDE.md`
- `CMakeLists.txt`
- `main/CMakeLists.txt`
- `main/idf_component.yml`
- `main/config/wifi_config.h.inc`
- `main/auranode_main.c`
- `main/string_utils.c` / `main/string_utils.h`
- `sdkconfig`
- `sdkconfig.ci`
- `build/project_description.json`

## SCD40 sensor

- `docs/SCD40模块资料/SCD40_SCD41_Datasheet.pdf`
- `docs/SCD40模块资料/SparkFun_SCD4x_Arduino_Library.rar`
  - Extracted to `/tmp/temp_docs_auranode/SparkFun_SCD4x_Arduino_Library/`
  - Key files:
    - `src/SparkFun_SCD4x_Arduino_Library.h`
    - `src/SparkFun_SCD4x_Arduino_Library.cpp`
    - `examples/Example1_BasicReadings/Example1_BasicReadings.ino`

## 1.3" OLED display

- `docs/1.3寸OLED显示屏模块资料V2.0/数据手册/1.30-SPEC ZJY-2864KSWLG01 VER A.pdf`
- `docs/1.3寸OLED显示屏模块资料V2.0/数据手册/中景园电子1.3OLED显示屏_驱动芯片手册.pdf`
- `docs/1.3寸OLED显示屏模块资料V2.0/原理图/中景园电子1.3OLED显示屏IIC接口原理图.pdf`
- `docs/1.3寸OLED显示屏模块资料V2.0/原理图/取模方法.pdf`

Example archives extracted to `/tmp/temp_docs_auranode/`:

- `中景园电子1.3OLED显示屏_STM32F103ZET6_IIC_V1.0/` — STM32 I2C example, see `HARDWARE/OLED/oled.c`, `oled.h`, `oledfont.h`.
- `中景园电子1.3寸OLED显示屏_C51系列_IIC应答_例程/` — C51 I2C example.
- `1.3寸OLED显示屏_arduino_IIC_例程/` — Arduino/U8glib I2C example.
- `中景园电子OLED字库资料/` — font data.
- `中景园电子OLE显示屏专用取模工具_Image2Lcd_32/` — Image2Lcd tool.

## ESP-IDF documentation

- `docs/esp_doc/index.rst`
- `docs/esp_doc/get-started/index.rst`
- `docs/esp_doc/api-reference/peripherals/i2c.rst`
- `docs/esp_doc/api-reference/peripherals/gpio.rst`
- `docs/esp_doc/api-reference/system/freertos.rst`
- `docs/esp_doc/api-reference/system/esp_timer.rst`
- `docs/esp_doc/migration-guides/release-6.x/6.0/peripherals.rst`

## Extraction scratch space

All compressed archives were extracted to `/tmp/temp_docs_auranode/` for reading. This directory is a scratch workspace and should not be committed.
