# Cấu hình mạng qua USB cho ESP32-S3

Firmware vận hành đọc một bản ghi cấu hình từ namespace NVS `smarthome`. Bản dùng để cấu hình qua USB có môi trường PlatformIO riêng. Chỉ nạp app image tương ứng trên bo đã nhận dạng, sau khi xác minh phân vùng và sao lưu theo kế hoạch dự án.

1. Build môi trường `esp32s3-n16r8-provision` và nạp app image provision vào vùng app đã xác minh.
2. Đóng serial monitor. Chạy `/usr/bin/python3 firmware/scripts/provision-network.py <cổng-COM-đã-xác-minh>` trên máy có PySerial. Điền cấu hình và nhấn RESET trên ESP32 khi công cụ yêu cầu. Hai mật khẩu được nhập ẩn.
3. Khi công cụ báo đã lưu NVS, nạp app image từ môi trường `esp32s3-n16r8` vào vùng app mà vẫn giữ nguyên NVS và bảng phân vùng. Kiểm tra nối Wi‑Fi, MQTT và telemetry.

Bản provision chỉ nhận một yêu cầu sau mỗi lần boot, trong thời hạn hai phút. Bản vận hành không nhận cấu hình qua serial. Nếu NVS thiếu cấu hình hợp lệ, bản vận hành báo cần cấu hình và dừng trước khi kết nối. NVS chưa được cấu hình mã hóa flash trong dự án này, nên cần kiểm soát quyền truy cập vật lý đến bo và bản sao lưu.

Khi build sketch `firmware/arduino/Combined/S3`, sao chép `secrets.local.h.example` thành `secrets.local.h` trong cùng thư mục và đặt mật khẩu AP nội bộ riêng. File `secrets.local.h` được Git bỏ qua; không commit mật khẩu.

## Lưu Wi-Fi nhà và hotspot

S3 trong nhà và ESP32 thường trong nhà có hai hồ sơ trên từng board:

| Hồ sơ | SSID và mật khẩu | Broker MQTT |
| --- | --- | --- |
| Wi-Fi nhà | Giữ cấu hình `network_v1` đang có | Giữ host hiện có |
| Hotspot điện thoại | Nhập qua USB và lưu riêng trong NVS | Nhập IP hoặc tên laptop trên hotspot |

Sau khi nạp đúng app provision mới, chạy `/usr/bin/python3 firmware/scripts/provision-network.py <cổng-đã-xác-minh> --hotspot`. Khi nhận xác nhận đã lưu, nạp lại app vận hành tương ứng. Dùng hai SSID khác nhau. Thêm hotspot không sửa mật khẩu Wi-Fi nhà hay tài khoản MQTT.

Khi mất Wi-Fi, app thử lại mạng đã kết nối gần nhất rồi luân phiên giữa hai hồ sơ. Để kiểm tra hotspot, bật 2,4 GHz hoặc chế độ tương thích trên điện thoại và cho laptop chạy gateway vào cùng mạng. Xác nhận broker đang lắng nghe ở địa chỉ của laptop trên hotspot. Nếu Wi-Fi hiện tại vẫn kết nối, board tiếp tục dùng mạng đó.

App vận hành nhận lệnh qua serial USB ở 115200, kết thúc bằng xuống dòng:

- `WIFI HOTSPOT`: chọn hồ sơ hotspot đã lưu và chỉ thử lại hồ sơ này khi mất kết nối. Dùng khi cần bật/tắt hotspot để thử mà vẫn giữ Wi-Fi nhà hoạt động.
- `WIFI AUTO`: bỏ khóa hotspot, quay lại tự chọn mạng. Nếu đang nối hotspot thì giữ kết nối hiện tại.
- `WIFI STATUS`: xem chế độ và hotspot đã lưu hay chưa. Không in SSID hoặc mật khẩu.

Chế độ chọn được giữ qua reboot. Khi gửi lệnh chọn, đợi phản hồi `WIFI_PROFILE_OK HOTSPOT` hoặc `WIFI_PROFILE_OK AUTO`.

## Build ba sketch vận hành từ bản clone

Dùng Arduino CLI với ESP32 core `esp32:esp32` 3.3.8. Cài các thư viện ArduinoJson 7.4.3, PubSubClient 2.8, DHT sensor library for ESPx 1.19 (header `DHTesp.h`), Adafruit GFX Library 1.13.0, Adafruit SH110X 2.1.15 và Adafruit BusIO 1.17.4. Có thể cài qua Library Manager. Đặt mật khẩu AP trong file local của S3 theo hướng dẫn trên.

Từ thư mục gốc repo:

```bash
bash firmware/arduino/build.sh s3
bash firmware/arduino/build.sh esp32
bash firmware/arduino/build.sh outdoor
```

Nếu thay board S3, đặt `SMARTHOME_PARENT_MAC` trong bản build Outdoor theo MAC Wi-Fi STA của S3 mới.
