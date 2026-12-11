#!/usr/bin/env python3
"""Send a classic ESP32 app image through the bench ESP-NOW relay."""
import argparse
import hashlib
import json
import secrets
import struct
import time
from pathlib import Path

import serial

CAPACITY = 224
MAGIC = 0x3241544F
BEGIN, DATA, FINISH, CANCEL = range(1, 5)


def exchange(port, session, kind, offset, payload=b""):
    frame = struct.pack("<IIIBB224s", MAGIC, session, offset, kind, len(payload), payload)
    prefix = f"OTA_ACK {session} {kind} {offset} "
    for _ in range(5):
        port.write(b"OTA FRAME " + frame.hex().encode() + b"\n")
        deadline = time.monotonic() + 1.5
        while time.monotonic() < deadline:
            line = port.readline().decode(errors="replace").strip()
            if not line.startswith(prefix):
                continue
            return int(line[len(prefix):])
    raise TimeoutError(f"No OTA ACK for frame kind={kind} offset={offset}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="USB serial port of the S3 relay")
    parser.add_argument("image", type=Path, help="Classic ESP32 app binary")
    parser.add_argument("--manifest", type=Path, help="version.json for the downloaded image")
    parser.add_argument("--bad-hash", action="store_true", help="Expect rejection at commit")
    args = parser.parse_args()
    image = args.image.read_bytes()
    if len(image) < 24 or len(image) > 0x140000 or image[0] != 0xE9 or image[12:14] != b"\0\0":
        parser.error("Expected a classic ESP32 app image that fits the SW02 OTA slot")
    digest = hashlib.sha256(image).digest()
    if args.manifest:
        manifest = json.loads(args.manifest.read_text())
        if (
            manifest.get("schema_version") != 1
            or manifest.get("device_id") != "SW02"
            or manifest.get("device_type") != "smart_switch"
            or manifest.get("hardware_id") != "esp32-devkit-v1"
            or manifest.get("size_bytes") != len(image)
            or manifest.get("sha256") != digest.hex()
        ):
            parser.error("version.json does not match the SW02 image")
    if args.bad_hash:
        digest = bytes([digest[0] ^ 1]) + digest[1:]
    session = secrets.randbelow(0xFFFFFFFF) + 1

    with serial.Serial(args.port, 115200, timeout=0.15, write_timeout=2) as port:
        try:
            if exchange(port, session, BEGIN, len(image), digest):
                raise RuntimeError("SW02 rejected OTA begin")
            for offset in range(0, len(image), CAPACITY):
                if exchange(port, session, DATA, offset, image[offset:offset + CAPACITY]):
                    raise RuntimeError(f"SW02 rejected data at {offset}")
                if offset % (CAPACITY * 256) == 0:
                    print(f"Transferred {offset}/{len(image)} bytes", flush=True)
            status = exchange(port, session, FINISH, len(image))
            if status != (5 if args.bad_hash else 0):
                raise RuntimeError(f"Unexpected OTA finish status: {status}")
        except (TimeoutError, RuntimeError):
            try:
                exchange(port, session, CANCEL, 0)
            except (TimeoutError, serial.SerialException):
                pass
            raise
    print("Bad hash rejected" if args.bad_hash else "SW02 accepted verified image. Check boot log.")


if __name__ == "__main__":
    main()
