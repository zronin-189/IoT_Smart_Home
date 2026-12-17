# SmartHome · Bàn giao

Hệ thống gồm hai board trong nhà và một board ngoài trời. ESP32-S3 làm cầu ESP-NOW cho board ngoài trời. Node-RED điều khiển và giám sát trong LAN, đồng thời chuyển telemetry và lệnh điều khiển giữa ThingsBoard và các board.

| Phần | File dùng để bắt đầu |
|---|---|
| Firmware ESP32-S3 trong nhà | [S3.ino](firmware/arduino/Combined/S3/S3.ino) |
| Firmware ESP32 trong nhà | [Indoor.ino](firmware/arduino/Combined/Indoor/Indoor.ino) |
| Firmware ESP32 ngoài trời | [Outdoor.ino](firmware/arduino/Combined/Outdoor/Outdoor.ino) |
| Gateway và Node-RED | [Hướng dẫn khôi phục](docs/REBUILD_AND_DEMO.md) · [flows.json](gateway/flows.json) |
| ThingsBoard điều khiển và Opto | [ports-dashboard.json](thingsboard/ports-dashboard.json) |
| ThingsBoard theo dõi OTA ba board | [s3-ota-demo-dashboard.json](thingsboard/s3-ota-demo-dashboard.json) |
| Manifest và firmware phát hành | [Nhánh OTA](https://github.com/zronin-189/IoT_Smart_Home/tree/OTA) |

## Bắt đầu

1. Clone toàn bộ repo để giữ đúng đường dẫn thư viện chung. Dùng Arduino ESP32 core 3.3.8. Ba đích của [script build](firmware/arduino/build.sh) là `s3`, `esp32` và `outdoor`. Cài các thư viện ArduinoJson, PubSubClient, DHTesp, Adafruit GFX và Adafruit SH110X trước khi build.
2. Tạo cấu hình riêng từ [mẫu AP của S3](firmware/arduino/Combined/S3/secrets.local.h.example) và làm theo [hướng dẫn cấu hình qua USB](firmware/NETWORK_PROVISIONING.md).
3. Cài gateway và khôi phục hai dashboard theo [hướng dẫn khôi phục](docs/REBUILD_AND_DEMO.md). Cấu hình MQTT, IP và token trên máy sẽ chạy gateway.
4. Kiểm tra trang **Smart Home**, **Lịch sử DHT11** và **OTA** trên Node-RED. Trang OTA chỉ mô phỏng cập nhật phiên bản. Nhánh OTA có ba ảnh ứng dụng riêng theo board.

Tham khảo [các chế độ kết nối](docs/SMART_HOME_SYSTEM_MODES.md), [giao thức MQTT](docs/MQTT_PROTOCOL.md) và [thư mục lưu trữ](archive/README.md).
