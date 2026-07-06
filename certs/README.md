# Certificate Bundle

This directory contains trusted root CA certificates used by the device for TLS/HTTPS connections.

## For production

Replace `test_ca.pem` with real root CA certificates, e.g.:

- `isrg_root_x1.pem` — Let's Encrypt ISRG Root X1
- `dst_root_ca_x3.pem` — Let's Encrypt DST Root CA X3 (legacy)
- `amazon_root_ca1.pem` — AWS IoT
- Any other CA your MQTT/HTTP broker uses

Download from the CA's official website.

## How it works

During build, `tools/build_ca_bundle.py` concatenates all `.pem` files here into `build/ca_bundle.pem`, which is then embedded into the firmware binary. mbedTLS automatically selects the correct root CA to verify the server certificate chain.

## Current file

- `test_ca.pem` — Self-signed test CA for development only. Do not ship with this.
