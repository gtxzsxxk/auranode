#!/bin/bash
set -e

KEY_DIR="${KEY_DIR:-$(pwd)/keys}"
mkdir -p "$KEY_DIR"

source ~/.espressif/tools/activate_idf_v6.0.2.sh

idf.py set-target esp32c3

# Generate signing/encryption keys if missing.
if [ ! -f "$KEY_DIR/flash_encryption_key.bin" ]; then
	espsecure.py generate_flash_encryption_key "$KEY_DIR/flash_encryption_key.bin"
	echo "Generated flash encryption key: $KEY_DIR/flash_encryption_key.bin"
fi

if [ ! -f "$KEY_DIR/secure_boot_signing_key.pem" ]; then
	espsecure.py generate_signing_key "$KEY_DIR/secure_boot_signing_key.pem"
	echo "Generated secure boot signing key: $KEY_DIR/secure_boot_signing_key.pem"
fi

# Build with release security defaults.
# This creates a fresh sdkconfig from sdkconfig.defaults.release.
rm -f sdkconfig
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.release" build

echo "Release build complete."
echo "Keys stored in: $KEY_DIR"
echo "Flash with (adjust PORT):"
echo "  idf.py -p PORT flash"
