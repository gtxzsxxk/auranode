# SCD41 Reader Driver + 5-Second UART Print Task

## Goal

Implement the first slice of AuraNode firmware: read CO₂, temperature, and humidity from the Sensirion SCD41 over I²C, and print the values to the default serial console every 5 seconds from a dedicated FreeRTOS task.

## Hardware assumptions

- Target: ESP32-C3 (single-core RISC-V).
- SCD41 slave address: `0x62`.
- I²C pins (ESP32-C3 SuperMini): SDA = GPIO8, SCL = GPIO9.
- I²C speed: 100 kHz standard mode.
- Module has on-board 4.7 kΩ pull-ups, but the driver enables ESP-IDF internal pull-ups as a fallback for prototyping.
- Device is mains-powered, so power consumption is not a primary constraint.

## Approach

Use the ESP-IDF v6.0.2 I²C master driver (`driver/i2c_master.h`) directly. Do not port the SparkFun Arduino library or add an external component. This keeps the build minimal under `MINIMAL_BUILD ON` and makes it easy to share the I²C bus with the OLED driver later.

Measurement mode: SCD41 **normal periodic measurement** (`start_periodic_measurement`, 0x21B1). The sensor produces a new sample every 5 seconds internally. The firmware polls `get_data_ready_status` and reads the data when ready.

## Modules and files

### `main/scd41.h`

Public API:

```c
esp_err_t scd41_init(i2c_master_bus_handle_t bus_handle, i2c_master_dev_handle_t *out_dev);
esp_err_t scd41_start_periodic_measurement(i2c_master_dev_handle_t dev);
esp_err_t scd41_get_data_ready_status(i2c_master_dev_handle_t dev, bool *ready);
esp_err_t scd41_read_measurement(i2c_master_dev_handle_t dev, uint16_t *co2_ppm, float *temperature_c, float *rh_pct);
```

Also exposes the 7-bit address and recommended delay constants.

### `main/scd41.c`

- Command transmission helper using `i2c_master_transmit()`.
- Receive helper using `i2c_master_transmit_receive()`.
- CRC-8 implementation: polynomial `0x31`, init `0xFF`, no reflection, final XOR `0x00`, computed over each 16-bit data word.
- Data conversion:
  - CO₂: word[0] directly in ppm.
  - Temperature: `-45 + 175 * word[1] / 65536`.
  - Relative humidity: `100 * word[2] / 65536`.

### `main/auranode_main.c`

1. Create the I²C master bus with SDA=GPIO8, SCL=GPIO9, 100 kHz.
2. Call `scd41_init()` to add the SCD41 device.
3. Call `scd41_start_periodic_measurement()`.
4. Create FreeRTOS task `scd41_reader_task`:
   - Loop:
     - Poll `scd41_get_data_ready_status()` every 100 ms until it returns true.
     - Call `scd41_read_measurement()`.
     - If successful, `printf("CO2: %u ppm, T: %.2f C, RH: %.2f %%\n", ...)`.
     - Delay 5000 ms before the next iteration.
5. Remove the existing hello-world 10-second countdown and `esp_restart()`.

## Dependencies

Update `main/CMakeLists.txt`:

```cmake
idf_component_register(SRCS "auranode_main.c" "scd41.c"
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_driver_i2c)
```

## Error handling

- `i2c_master_transmit` / `i2c_master_transmit_receive` failures are logged with `ESP_LOGE` and the corresponding `esp_err_t` name.
- CRC mismatch causes the sample to be discarded and an error log.
- No firmware reboot on transient I²C errors; the reader task continues to the next 5-second cycle.

## Testing

1. Build for `esp32c3`:
   ```bash
   source ~/.espressif/tools/activate_idf_v6.0.2.sh
   idf.py set-target esp32c3
   idf.py build
   ```
2. Flash and monitor:
   ```bash
   idf.py -p /dev/ttyUSB0 flash monitor
   ```
3. Verify the console prints CO₂/T/RH every ~5 seconds.

## Notes / future work

- This design intentionally does not include the OLED driver; that will reuse the same I²C bus handle.
- Altitude/pressure compensation and ASC/FRC calibration are out of scope for this first slice.
- The `measure_single_shot` mode is not used because the device is plugged in and normal periodic measurement gives the simplest 5-second update cadence.
