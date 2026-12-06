#!/usr/bin/env python3
"""Send network settings to the dedicated ESP32 USB provisioning build."""
import argparse
import getpass
import json
import sys
import time

import serial


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="Verified ESP32 serial port")
    args = parser.parse_args()
    if not sys.stdin.isatty() or not sys.stderr.isatty():
        parser.error("Run in an interactive terminal so passwords can be entered privately.")
    settings = {
        "ssid": input("Wi-Fi SSID: "),
        "wifi_password": getpass.getpass("Wi-Fi password: "),
        "host": input("MQTT host: "),
        "port": int(input("MQTT port [1883]: ") or "1883"),
        "username": input("MQTT username [esp]: ") or "esp",
        "mqtt_password": getpass.getpass("MQTT password: "),
    }
    payload = json.dumps(settings, ensure_ascii=False).encode()
    if not 0 < settings["port"] <= 65535 or len(payload) > 768:
        parser.error("Settings are outside the supported limits.")
    with serial.Serial(args.port, 115200, timeout=0.25, write_timeout=2) as port:
        print("Reset the provisioning firmware with the board RESET button.")
        deadline = time.monotonic() + 20
        sent = False
        while time.monotonic() < deadline:
            line = port.readline(256).strip()
            if line == b"NETWORK_PROVISION_READY" and not sent:
                port.write(payload + b"\n")
                sent = True
            elif line == b"NETWORK_PROVISION_OK" and sent:
                print("Network settings saved to NVS.")
                return
            elif line in (b"NETWORK_PROVISION_FAILED", b"NETWORK_PROVISION_TIMEOUT"):
                raise RuntimeError("Board rejected the setup or provisioning timed out.")
    raise RuntimeError("No provisioning confirmation received.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError) as error:
        sys.exit(f"Provisioning failed: {error.__class__.__name__}")
