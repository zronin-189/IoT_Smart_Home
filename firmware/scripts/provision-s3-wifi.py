#!/usr/bin/env python3
"""Update only the S3 Wi-Fi settings over its dedicated USB setup app."""
import argparse
import getpass
import json
import os
import select
import sys
import termios
import time
import tty

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("port")
args = parser.parse_args()
if not sys.stdin.isatty() or not sys.stderr.isatty():
    parser.error("Use an interactive terminal for hidden password entry.")
ssid = input("Tên Wi-Fi 2,4 GHz: ")
password = getpass.getpass("Mật khẩu Wi-Fi: ")
if not 0 < len(ssid.encode()) <= 32 or len(password.encode()) > 64:
    parser.error("Invalid Wi-Fi configuration length.")
payload = json.dumps({"ssid": ssid, "wifi_password": password}, ensure_ascii=False).encode()
if len(payload) > 255:
    parser.error("Encoded Wi-Fi configuration is too long.")
with open(args.port, "r+b", buffering=0) as port:
    fd = port.fileno()
    previous = termios.tcgetattr(fd)
    try:
        tty.setraw(fd, termios.TCSANOW)
        attrs = termios.tcgetattr(fd)
        attrs[2] &= ~termios.HUPCL
        attrs[4] = attrs[5] = termios.B115200
        termios.tcsetattr(fd, termios.TCSANOW, attrs)
        deadline = time.monotonic() + 12
        sent = False
        buf = b""
        while time.monotonic() < deadline:
            if not select.select([fd], [], [], 0.25)[0]:
                continue
            chunk = os.read(fd, 256)
            if not chunk:
                sys.exit("Cổng USB đã ngắt kết nối.")
            lines = (buf + chunk).split(b"\n")
            buf = lines.pop()[-256:]
            for line in lines:
                line = line.strip()
                if line == b"WIFI_SETUP_READY" and not sent:
                    port.write(payload + b"\n")
                    sent = True
                elif line == b"WIFI_SETUP_OK" and sent:
                    print("WIFI_SETUP_OK: đã lưu Wi-Fi, giữ nguyên MQTT.")
                    sys.exit(0)
                elif line == b"WIFI_SETUP_FAILED":
                    sys.exit("S3 không lưu được Wi-Fi. Báo lại để kiểm tra cấu hình NVS.")
        sys.exit("Không nhận được xác nhận từ S3.")
    finally:
        termios.tcsetattr(fd, termios.TCSANOW, previous)
