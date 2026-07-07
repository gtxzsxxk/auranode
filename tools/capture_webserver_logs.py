#!/usr/bin/env python3
"""Capture ESP32-C3 serial output and filter for web_server/auth logs."""

import serial
import sys
import time

PORT = '/dev/ttyACM0'
BAUD = 115200
LOG_FILE = '/tmp/auranode_webserver.log'
KEYWORDS = [b'web_server', b'Login', b'Auth', b'Session', b'httpd_txrx']


def main():
    print(f"Starting serial capture on {PORT} at {BAUD} baud", file=sys.stderr)
    print(f"Filtered logs will be written to {LOG_FILE}", file=sys.stderr)

    while True:
        try:
            with serial.Serial(PORT, BAUD, timeout=1) as s:
                print("Serial port opened", file=sys.stderr)
                buf = b''
                with open(LOG_FILE, 'ab') as logf:
                    while True:
                        try:
                            data = s.read(1)
                        except serial.SerialException as e:
                            print(f"Serial read error: {e}", file=sys.stderr)
                            break

                        if not data:
                            continue

                        buf += data
                        if data == b'\n':
                            if any(k in buf for k in KEYWORDS):
                                sys.stdout.buffer.write(buf)
                                sys.stdout.flush()
                                logf.write(buf)
                                logf.flush()
                            buf = b''
        except serial.SerialException as e:
            print(f"Failed to open serial port: {e}, retrying in 2s",
                  file=sys.stderr)
            time.sleep(2)
        except KeyboardInterrupt:
            print("Interrupted", file=sys.stderr)
            break


if __name__ == '__main__':
    main()
