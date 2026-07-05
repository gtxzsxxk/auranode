#!/usr/bin/env python3
"""Generate an NVS partition image containing the device cert/key."""

import argparse
import csv
import os
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cert", required=True)
    parser.add_argument("--key", required=True)
    parser.add_argument("--csv", default="main/config/nvs_config.csv")
    parser.add_argument("--output", default="build/nvs_config.bin")
    parser.add_argument("--size", default="0x6000")
    args = parser.parse_args()

    os.makedirs(os.path.dirname(args.output), exist_ok=True)

    with open(args.csv) as f:
        rows = list(csv.reader(f))

    # Remove any existing cert/key rows and re-add them
    rows = [r for r in rows if r and r[0] not in ("device_cert", "device_key")]
    rows.append(["device_cert", "file", "string", args.cert])
    rows.append(["device_key", "file", "string", args.key])

    tmp_csv = os.path.join(os.path.dirname(args.output), "nvs_config_with_cert.csv")
    with open(tmp_csv, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerows(rows)

    idf_path = os.environ.get("IDF_PATH")
    if not idf_path:
        raise RuntimeError("IDF_PATH environment variable is not set")

    generator = os.path.join(
        idf_path,
        "components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py",
    )

    subprocess.check_call(
        [
            sys.executable,
            generator,
            "generate",
            tmp_csv,
            args.output,
            args.size,
        ]
    )

    print(f"Generated NVS partition: {args.output}")


if __name__ == "__main__":
    main()
