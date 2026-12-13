#!/usr/bin/env python3
"""Send network settings to the dedicated ESP32 USB provisioning build."""
import argparse
import ast
import getpass
import json
import re
import sys
import time
from pathlib import Path



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="Verified ESP32 serial port")
    parser.add_argument("--host", help="Set the MQTT host")
    parser.add_argument("--wifi", action="store_true", help="Update Wi-Fi settings while keeping MQTT credentials")
    parser.add_argument("--hotspot", action="store_true", help="Save a second Wi-Fi profile without replacing the primary network")
    parser.add_argument("--bootstrap-local-mqtt", action="store_true", help="Initialize NVS using MQTT credentials from ignored firmware/include/secrets.local.h")
    parser.add_argument("--mqtt-from-local", action="store_true", help="Patch only MQTT username/password from ignored firmware/include/secrets.local.h")
    args = parser.parse_args()
    if args.hotspot and (args.wifi or args.bootstrap_local_mqtt or args.mqtt_from_local):
        parser.error("--hotspot must be used separately from other configuration modes.")
    if args.bootstrap_local_mqtt and not args.wifi:
        parser.error("--bootstrap-local-mqtt requires --wifi.")
    if args.bootstrap_local_mqtt and args.mqtt_from_local:
        parser.error("Choose either --bootstrap-local-mqtt or --mqtt-from-local.")
    if not args.mqtt_from_local and (not sys.stdin.isatty() or not sys.stderr.isatty()):
        parser.error("Run in an interactive terminal so passwords can be entered privately.")
    if args.hotspot:
        ssid = input("Hotspot SSID: ")
        password = getpass.getpass("Hotspot password: ")
        host = args.host or input("MQTT host/IP on hotspot: ").strip()
        if not (1 <= len(ssid.encode()) <= 32 and len(password.encode()) <= 64
                and 1 <= len(host.encode()) <= 127
                and all("\x00" not in value for value in (ssid, password, host))):
            parser.error("Hotspot SSID, password or MQTT host is outside the supported limits.")
        settings = {"hotspot": {"ssid": ssid, "wifi_password": password, "host": host}}
    elif args.wifi:
        settings = {
            "ssid": input("Wi-Fi SSID: "),
            "wifi_password": getpass.getpass("Wi-Fi password: "),
        }
        if args.bootstrap_local_mqtt:
            secret_header = Path(__file__).resolve().parents[1] / "include" / "secrets.local.h"
            source = secret_header.read_text()

            def local_value(name):
                match = re.search(r"^\s*#define\s+" + re.escape(name) + r"\s+(.+?)\s*$", source, re.M)
                if not match:
                    raise RuntimeError("Local MQTT settings are incomplete in secrets.local.h.")
                value = match.group(1)
                try:
                    return int(value) if name == "MQTT_PORT" else ast.literal_eval(value)
                except (SyntaxError, ValueError):
                    raise RuntimeError("Local MQTT settings are invalid in secrets.local.h.") from None

            settings.update({
                "host": args.host or local_value("MQTT_HOST"),
                "port": local_value("MQTT_PORT"),
                "username": local_value("MQTT_USERNAME"),
                "mqtt_password": local_value("MQTT_PASSWORD"),
            })
        elif args.host:
            settings["host"] = args.host
    elif args.mqtt_from_local:
        secret_header = Path(__file__).resolve().parents[1] / "include" / "secrets.local.h"
        source = secret_header.read_text()

        def local_value(name):
            match = re.search(r"^\s*#define\s+" + re.escape(name) + r"\s+(.+?)\s*$", source, re.M)
            if not match:
                raise RuntimeError("Local MQTT settings are incomplete in secrets.local.h.")
            try:
                return ast.literal_eval(match.group(1))
            except (SyntaxError, ValueError):
                raise RuntimeError("Local MQTT settings are invalid in secrets.local.h.") from None

        settings = {
            "username": local_value("MQTT_USERNAME"),
            "mqtt_password": local_value("MQTT_PASSWORD"),
        }
    elif args.host:
        settings = {"host": args.host}
    else:
        settings = {
            "ssid": input("Wi-Fi SSID: "),
            "wifi_password": getpass.getpass("Wi-Fi password: "),
            "host": input("MQTT host/IP (mDNS, e.g. laptop-name.local): "),
            "port": int(input("MQTT port [1883]: ") or "1883"),
            "username": input("MQTT username [esp]: ") or "esp",
            "mqtt_password": getpass.getpass("MQTT password: "),
        }
    if args.host and (not args.host.strip() or len(args.host) > 127):
        parser.error("MQTT host must contain 1–127 characters.")
    payload = json.dumps(settings, ensure_ascii=False).encode()
    if ("port" in settings and not 0 < settings["port"] <= 65535) or len(payload) > 768:
        parser.error("Settings are outside the supported limits.")
    import serial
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
                raise RuntimeError("Board rejected the settings or its provisioning window expired.")
    raise RuntimeError("No provisioning confirmation received.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError) as error:
        sys.exit(f"Provisioning failed: {error}")
