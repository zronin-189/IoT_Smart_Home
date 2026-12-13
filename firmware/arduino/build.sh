#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
case "${1:-}" in
  s3) sketch=Combined/S3; board=esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi ;;
  s3-wifi) sketch=S3WifiSetup; board=esp32:esp32:esp32s3 ;;
  esp32) sketch=Combined/Indoor; board=esp32:esp32:esp32 ;;
  outdoor) sketch=Combined/Outdoor; board=esp32:esp32:esp32 ;;
  *) echo "Usage: $0 s3|s3-wifi|esp32|outdoor" >&2; exit 2 ;;
esac
library_args=()
if [[ "$sketch" == Combined/* && -d "$root/.agent-tmp/dual-mode/deps" ]]; then
  library_args+=(--libraries "$root/.agent-tmp/dual-mode/deps")
fi
arduino-cli compile "${library_args[@]}" --fqbn "$board" --build-path "$root/.agent-tmp/arduino/$sketch" --build-property "compiler.cpp.extra_flags=\"-I$root/firmware/include\" \"-I$root/firmware/arduino/$sketch\"" "$root/firmware/arduino/$sketch"
