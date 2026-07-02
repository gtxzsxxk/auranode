# AuraNode

ESP-IDF firmware for an ESP32-C3 environmental data node.

This project is under development. It currently runs the stock ESP-IDF hello-world application while the SCD40/OLED drivers are being integrated.

## Project structure

- `CMakeLists.txt` — top-level project configuration.
- `main/auranode_main.c` — application entry point (`app_main`).
- `main/CMakeLists.txt` — component registration.
- `pytest_auranode.py` — pytest-embedded test scripts.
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
