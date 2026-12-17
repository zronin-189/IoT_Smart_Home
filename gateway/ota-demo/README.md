# Three board OTA demo

This folder contains a visual, status-only OTA demo for `INDOOR_S3`, `INDOOR_ESP32`, and `OUTDOOR_ESP32`.

- The root `version.json` on the `OTA` branch maps each board to a distinct demo artifact.
- The `.bin` files under `S3_indoor/`, `Base_indoor/`, and `Base_outdoor/` are compiled application images. The manifest keeps `simulation: true` to describe the dashboard behavior.
- The Node-RED update button changes demo telemetry only; it never downloads or writes an image.
- Firmware reports its current version and demo transport. S3/Indoor report Wi-Fi; Outdoor reports ESP-NOW through S3.

To regenerate the Node-RED flow fragment or ThingsBoard exports, use `generate.cjs` with a fresh input/output path. Keep the deployed device-management flow as the input so unrelated live changes are retained.
