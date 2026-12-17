#!/usr/bin/env python3
"""Create/update the shared ESP MQTT account and its scoped Mosquitto ACL."""
import datetime
import argparse
import json
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
SECRETS = ROOT / "firmware/include/secrets.local.h"
PASSWORD_FILE = "/etc/mosquitto/passwords-smarthome"
ACL_FILE = "/etc/mosquitto/acl-smarthome"
USERNAME = "esp_device"
MODULE_IDS = (
    "INDOOR_S3_J3",
    "INDOOR_S3_J4",
    "OUTDOOR_ESP32_J3",
    "OUTDOOR_ESP32_J4",
)


def set_define(source: str, name: str, value: str) -> str:
    import re

    pattern = re.compile(r"^(\s*#define\s+" + re.escape(name) + r"\s+).+$", re.M)
    updated, count = pattern.subn(lambda match: match.group(1) + json.dumps(value), source)
    if count != 1:
        raise RuntimeError(f"Expected exactly one {name} definition in secrets.local.h.")
    return updated


def write_secret_header(password: str) -> None:
    source = SECRETS.read_text()
    source = set_define(source, "MQTT_USERNAME", USERNAME)
    source = set_define(source, "MQTT_PASSWORD", password)
    temp_path = SECRETS.with_suffix(".h.tmp")
    try:
        fd = os.open(temp_path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        with os.fdopen(fd, "w") as stream:
            stream.write(source)
        os.chmod(temp_path, 0o600)
        os.replace(temp_path, SECRETS)
        os.chmod(SECRETS, 0o600)
    finally:
        if temp_path.exists():
            temp_path.unlink()


ACL_HELPER = r'''import datetime, os, shutil, tempfile
from pathlib import Path

acl = Path("/etc/mosquitto/acl-smarthome")
modules = ("INDOOR_S3_J3", "INDOOR_S3_J4", "OUTDOOR_ESP32_J3", "OUTDOOR_ESP32_J4")
block = ["user esp_device"]
for module in modules:
    block.extend((f"topic read home/{module}/cmd",
                  f"topic write home/{module}/info",
                  f"topic write home/{module}/status",
                  f"topic write home/{module}/state",
                  f"topic write home/{module}/telemetry",
                  f"topic write home/{module}/ack"))
if not acl.is_file():
    raise SystemExit("ACL file is missing; no broker ACL changes were made.")
original = acl.read_text()
lines = original.splitlines()
start = None
kept = []
for line in lines:
    if line.strip() == "user esp_device":
        start = True
        continue
    if start and line.lstrip().startswith("user "):
        start = False
    if not start:
        kept.append(line)
if kept and kept[-1].strip():
    kept.append("")
new_text = "\n".join(kept + block) + "\n"
stamp = datetime.datetime.now().strftime("%Y%m%d%H%M%S")
backup = acl.with_name(f"acl-smarthome.before-esp-device-{stamp}")
shutil.copy2(acl, backup)
st = acl.stat()
fd, temp_name = tempfile.mkstemp(prefix=".acl-smarthome-", dir=acl.parent)
try:
    with os.fdopen(fd, "w") as out:
        out.write(new_text)
    os.chmod(temp_name, st.st_mode & 0o777)
    os.chown(temp_name, st.st_uid, st.st_gid)
    os.replace(temp_name, acl)
finally:
    if os.path.exists(temp_name):
        os.unlink(temp_name)
print(f"ACL updated; backup: {backup}")
'''


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dry-run", action="store_true", help="Show the scoped module IDs without changing files")
    args = parser.parse_args()
    if args.dry_run:
        print(f"MQTT role: {USERNAME}")
        print("Scoped module IDs: " + ", ".join(MODULE_IDS))
        return 0
    if os.geteuid() == 0:
        raise RuntimeError("Run as the regular desktop user; the script requests sudo only for broker files.")
    if not SECRETS.is_file():
        raise RuntimeError("firmware/include/secrets.local.h is missing.")
    print("Enter your normal sudo password if prompted; MQTT password will remain hidden.")
    subprocess.run(["sudo", "-v"], check=True)
    subprocess.run(["sudo", "-n", "test", "-f", PASSWORD_FILE], check=True)
    subprocess.run(["sudo", "-n", "test", "-f", ACL_FILE], check=True)
    password = secrets.token_urlsafe(32)
    write_secret_header(password)
    print("Local ESP MQTT credential prepared with mode 600.")
    result = subprocess.run(
        ["sudo", "-n", "mosquitto_passwd", PASSWORD_FILE, USERNAME],
        input=(password + "\n" + password + "\n").encode(),
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    if result.returncode:
        raise RuntimeError("Mosquitto password update failed; no password was printed.")
    helper = ROOT / ".agent-tmp/apply-esp-device-acl.py"
    helper.parent.mkdir(mode=0o700, exist_ok=True)
    helper.write_text(ACL_HELPER)
    os.chmod(helper, 0o600)
    result = subprocess.run(["sudo", "-n", "python3", str(helper)], capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError("ACL update failed; inspect the reported system error without sharing credentials.")
    print(result.stdout.strip())
    result = subprocess.run(["sudo", "-n", "systemctl", "reload", "mosquitto"], capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError("ACL/password were written, but Mosquitto reload failed; broker changes are not active yet.")
    print("Mosquitto reloaded. Existing MQTT users were preserved.")
    print("Next: provision this credential to the S3 NVS, then verify MQTT status and Node-RED messages.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, subprocess.CalledProcessError, RuntimeError) as error:
        sys.exit(f"Configuration failed: {error}")
