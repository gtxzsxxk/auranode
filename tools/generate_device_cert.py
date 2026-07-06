#!/usr/bin/env python3
"""Generate a self-signed RSA device certificate and private key."""

import argparse
import datetime
import os


def main():
    try:
        from cryptography import x509
        from cryptography.hazmat.primitives import hashes, serialization
        from cryptography.hazmat.primitives.asymmetric import rsa
    except ImportError as e:
        raise RuntimeError("Missing 'cryptography' package. Run: pip install cryptography") from e

    parser = argparse.ArgumentParser()
    parser.add_argument("--hostname", default="auranode-default.local")
    parser.add_argument("--validity", type=int, default=3650)
    parser.add_argument("--out-cert", default="build/device_cert.pem")
    parser.add_argument("--out-key", default="build/device_key.pem")
    args = parser.parse_args()

    os.makedirs(os.path.dirname(args.out_cert), exist_ok=True)
    os.makedirs(os.path.dirname(args.out_key), exist_ok=True)

    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)

    subject = issuer = x509.Name([
        x509.NameAttribute(x509.NameOID.COMMON_NAME, args.hostname),
    ])

    cert = (
        x509.CertificateBuilder()
        .subject_name(subject)
        .issuer_name(issuer)
        .public_key(key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(datetime.datetime.utcnow())
        .not_valid_after(
            datetime.datetime.utcnow()
            + datetime.timedelta(days=args.validity)
        )
        .add_extension(
            x509.SubjectAlternativeName([x509.DNSName(args.hostname)]),
            critical=False,
        )
        .sign(key, hashes.SHA256())
    )

    with open(args.out_cert, "wb") as f:
        f.write(cert.public_bytes(serialization.Encoding.PEM))

    with open(args.out_key, "wb") as f:
        f.write(
            key.private_bytes(
                encoding=serialization.Encoding.PEM,
                format=serialization.PrivateFormat.TraditionalOpenSSL,
                encryption_algorithm=serialization.NoEncryption(),
            )
        )

    print(f"Generated device certificate: {args.out_cert}")
    print(f"Generated device private key: {args.out_key}")


if __name__ == "__main__":
    main()
