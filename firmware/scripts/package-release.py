#!/usr/bin/env python3
"""Validate and package locally built ESP32-S3 application images."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

FIRMWARE = Path(__file__).resolve().parents[1]
HARDWARE = "esp32s3-n16r8"
SLOT_SIZE = 0x140000  # Both OTA slots in the verified board partition table.
VERSIONS = (
    ("1.0.0", HARDWARE, 5000, "Baseline telemetry every five seconds."),
    ("1.1.0", f"{HARDWARE}-v1_1_0", 2000, "Telemetry every two seconds."),
    ("1.2.0", f"{HARDWARE}-v1_2_0", 2000, "Add mqtt_uptime_s to telemetry."),
    ("1.3.0", f"{HARDWARE}-v1_3_0", 2000, "Enable OTA checks and installation for future updates."),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--esptool", type=Path, required=True, help="PlatformIO esptool.py path")
    parser.add_argument("--output", type=Path, required=True, help="New local directory for candidate images")
    parser.add_argument("--version", choices=[item[0] for item in VERSIONS], action="append",
                        help="Package only these versions (default: the three Phase 5A images)")
    args = parser.parse_args()
    selected = args.version or ["1.0.0", "1.1.0", "1.2.0"]
    entries = []
    binaries = []
    for version, environment, interval, changelog in VERSIONS:
        if version not in selected:
            continue
        path = FIRMWARE / ".pio/build" / environment / "firmware.bin"
        data = path.read_bytes()
        if not 36 <= len(data) <= SLOT_SIZE or data[32:36] != bytes.fromhex("3254cdab"):
            parser.error(f"{version}: invalid app image or image exceeds the OTA slot.")
        info = subprocess.check_output(
            [sys.executable, str(args.esptool), "--chip", "esp32s3", "image_info", str(path)],
            text=True,
        )
        if not re.search(r"Checksum: .*\(valid\)", info) or not re.search(
            r"Validation Hash: .*\(valid\)", info
        ):
            parser.error(f"{version}: esptool did not confirm the image checksum and hash.")
        if version.encode() + b"\0" not in data or b"NETWORK_PROVISION_READY" in data:
            parser.error(f"{version}: version marker missing or provisioning firmware detected.")
        if (b"mqtt_uptime_s" in data) != (version in {"1.2.0", "1.3.0"}):
            parser.error(f"{version}: unexpected telemetry field marker.")
        if (b"/ota/cmd" in data) != (version == "1.3.0"):
            parser.error(f"{version}: unexpected OTA command marker.")
        name = f"firmware-{HARDWARE}-{version}.bin"
        entries.append({
            "schema_version": 1,
            "device_type": "smart_switch",
            "hardware_id": HARDWARE,
            "version": version,
            "asset_name": name,
            "size_bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
            "telemetry_interval_ms": interval,
            "changelog": changelog,
        })
        binaries.append((name, data))

    args.output.mkdir(parents=True, exist_ok=False)
    for name, data in binaries:
        (args.output / name).write_bytes(data)
    (args.output / "candidates.json").write_text(json.dumps(entries, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
