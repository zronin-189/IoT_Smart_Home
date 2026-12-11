# Danh mục phần cứng ESP32

Cập nhật lần cuối: 2026-12-09. MAC là định danh phần cứng; không phải credential. Không lưu Wi-Fi password, MQTT password hay ThingsBoard token tại đây.

| Nhãn | Vai trò hiện tại | Board/MCU đã đọc | MAC Wi-Fi STA | USB serial adapter | Cổng hiện tại | Ghi chú |
|---|---|---|---|---|---|---|
| `INDOOR_PARENT` / SW01 | Board trong nhà; Wi-Fi/MQTT gateway và ESP-NOW parent | ESP32-S3 QFN56 rev 0.2, PSRAM 8 MB, flash 16 MB | `98:3d:ae:ea:6b:90` | QinHeng `1a86:55d3`, USB serial `5CE5226325` | `/dev/ttyACM0` | Vai trò theo xác nhận mới nhất; provisioning laptop đã lưu NVS, production SW01 chưa nạp lại. |
| `OUTDOOR_CHILD` / SW02 | Board ngoài trời; ESP-NOW child | ESP32-D0WD-V3 rev 3.1; board 38 chân theo xác nhận người dùng, flash 4 MB | `fc:e8:c0:7b:8a:88` | Silicon Labs CP2102, USB serial `0001` | `/dev/ttyUSB0` | Firmware hiện tại cần thay sang outdoor-child pair-test; UART hoạt động. |

## Bộ nhớ và phân vùng

- ESP32 thường: flash 4 MB; ESP32-S3 N16R8: flash 16 MB và PSRAM 8 MB. Đây là hai cấu hình board đang dùng trong dự án.
- `[verified: S3 partition read, 2026-12-09]` S3 vật lý có 16 MB flash nhưng bảng phân vùng hiện tại dùng layout 4 MB: app0/app1 mỗi slot `0x140000` (1,310,720 byte), cùng NVS/OTA metadata/SPIFFS/coredump. Phần flash còn lại chưa được chia phân vùng.
- Lượt triển khai hiện tại giữ nguyên bảng phân vùng trên board; build targets S3 dùng `default.csv` để không tạo OTA image vượt quá kích thước slot đang có. Không ghi bảng phân vùng.

## Xác minh

- `[verified: esptool 4.7.0 chip_id + user confirmation, 2026-12-09]` Board trong nhà là ESP32-S3 QFN56 rev 0.2, MAC `98:3d:ae:ea:6b:90`; board ngoài trời là ESP32-D0WD-V3 rev 3.1, MAC `fc:e8:c0:7b:8a:88`.
- `[verified: esptool 4.7.0 flash_id]` Board S3 báo flash 16 MB và PSRAM 8 MB; board ESP32 thường báo flash 4 MB.
- `[verified: USB enumeration, 2026-12-08]` Adapter QinHeng `5CE5226325` ánh xạ `/dev/ttyACM0`; CP2102 `0001` ánh xạ `/dev/ttyUSB0`.
- Vai trò mới theo xác nhận người dùng: S3 là indoor gateway/parent, ESP32 thường là outdoor child. Pair-test xác nhận ESP32 thường trao đổi ESP-NOW với S3 pair-test; chưa có bằng chứng board hỏng.
- Node-RED chiếm `/dev/ttyUSB0` khi chạy; dừng riêng PM2 app `node-red` trước khi dùng cổng này. Đã khởi động lại sau test.
- Trước mỗi thao tác ghi, đọc lại `/dev/serial/by-id` và so MAC từ esptool; không dựa riêng vào số cổng `/dev/ttyACM*`.
