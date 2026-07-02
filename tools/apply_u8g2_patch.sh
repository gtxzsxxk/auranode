#!/usr/bin/env bash
# Apply a local patch to the managed nixy4__u8g2 component so that it
# declares esp_driver_gpio as a requirement. This is required because
# nixy4/u8g2 v0.1.4's bundled esp32_hw_i2c.c includes driver/gpio.h but
# the component does not list esp_driver_gpio in its REQUIRES.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
COMPONENT_DIR="${PROJECT_ROOT}/managed_components/nixy4__u8g2"
PATCH_FILE="${PROJECT_ROOT}/patches/nixy4__u8g2-esp_driver_gpio.patch"

if [[ ! -d "${COMPONENT_DIR}" ]]; then
	echo "Error: ${COMPONENT_DIR} not found. Run 'idf.py reconfigure' first."
	exit 1
fi

if grep -q "esp_driver_gpio" "${COMPONENT_DIR}/CMakeLists.txt"; then
	echo "Patch already applied."
	exit 0
fi

patch -d "${COMPONENT_DIR}" -p1 < "${PATCH_FILE}"
echo "Patch applied successfully."
