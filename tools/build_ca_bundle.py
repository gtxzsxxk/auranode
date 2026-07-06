#!/usr/bin/env python3
"""Build a CA bundle from ./certs/*.pem."""

import argparse
import glob
import os


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--certs-dir", default="./certs")
    parser.add_argument("--output", default="build/ca_bundle.pem")
    args = parser.parse_args()

    os.makedirs(os.path.dirname(args.output), exist_ok=True)

    paths = sorted(glob.glob(os.path.join(args.certs_dir, "*.pem")))
    if not paths:
        raise RuntimeError(f"No .pem files found in {args.certs_dir}")

    with open(args.output, "w") as out:
        for path in paths:
            with open(path) as f:
                data = f.read().strip()
                if data:
                    out.write(data)
                    out.write("\n\n")

    total = len(paths)
    print(f"Built CA bundle from {total} certificate(s): {args.output}")


if __name__ == "__main__":
    main()
