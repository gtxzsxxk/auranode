# AuraNode

ESP-IDF firmware for an ESP32-C3 environmental data node.

This project is a fully functional ESP-IDF firmware. It reads CO₂, temperature, and humidity from a Sensirion SCD41 sensor, displays them on a 1.3" SH1106 OLED, hosts a Wi-Fi provisioning AP + STA, serves a web dashboard with a REST API, and publishes telemetry to an MQTT broker or ThingsBoard host.

## Project structure

- `CMakeLists.txt` — top-level project configuration.
- `main/auranode_main.c` — application entry point (`app_main`).
- `main/CMakeLists.txt` — component registration.
- `main/idf_component.yml` — component-manager manifest (u8g2, mdns, mqtt).
- `main/config/` — build-time Wi-Fi config template and generated header.
- `sdkconfig` / `sdkconfig.ci` — project configuration.

## Build

Activate the ESP-IDF environment first:

```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py set-target esp32c3
idf.py build
```

See `CLAUDE.md` for the full project guidance.

## Code style

AuraNode follows the Linux Kernel Coding Style for C source files. Formatting is enforced by `clang-format` via `pre-commit`.

Install the hook once:

```bash
pip install pre-commit
pre-commit install
```

Lint all files manually:

```bash
pre-commit run --all-files
```

The hook will block any commit that introduces unformatted C/H code.
