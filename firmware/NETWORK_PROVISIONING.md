# Cấu hình mạng qua USB cho ESP32-S3

SSID và mật khẩu Wi-Fi nhà được đặt trong file local firmware/include/wifi.local.h, dùng chung cho cả ba sketch Combined. ESP32 tự nhận địa chỉ LAN qua DHCP. NVS smarthome vẫn giữ cấu hình broker MQTT và hồ sơ hotspot dự phòng. Bản provision qua USB dùng để cài thông tin broker MQTT.

1. Build môi trường `esp32s3-n16r8-provision` và nạp app image provision vào vùng app đã xác minh.
2. Đóng serial monitor. Chạy `/usr/bin/python3 firmware/scripts/provision-network.py <cổng-COM-đã-xác-minh>` trên máy có PySerial. Điền cấu hình và nhấn RESET trên ESP32 khi công cụ yêu cầu. Hai mật khẩu được nhập ẩn.
3. Khi công cụ báo đã lưu NVS, nạp app image từ môi trường `esp32s3-n16r8` vào vùng app mà vẫn giữ nguyên NVS và bảng phân vùng. Kiểm tra nối Wi‑Fi, MQTT và telemetry.

Bản provision chỉ nhận một yêu cầu sau mỗi lần boot, trong thời hạn hai phút. Bản vận hành không nhận cấu hình MQTT qua serial. File Wi-Fi local được ưu tiên làm Wi-Fi nhà; nếu SSID để trống, S3 và Indoor dùng hồ sơ Wi-Fi nhà trong NVS để tương thích thiết bị đã cấu hình. MQTT vẫn cần thông tin broker và tài khoản trong NVS.

Khi clone dự án, sao chép firmware/include/wifi.local.h.example thành firmware/include/wifi.local.h rồi sửa SMART_HOME_WIFI_SSID và SMART_HOME_WIFI_PASSWORD. File local bị Git bỏ qua. Khi build S3, cũng sao chép firmware/arduino/Combined/S3/secrets.local.h.example thành secrets.local.h trong thư mục S3 và đặt mật khẩu AP nội bộ riêng.

## Lưu Wi-Fi nhà và hotspot

S3 trong nhà và ESP32 thường trong nhà có hai hồ sơ trên từng board:

| Hồ sơ | SSID và mật khẩu | Broker MQTT |
| --- | --- | --- |
| Wi-Fi nhà | Ưu tiên SSID/mật khẩu trong wifi.local.h; nếu SSID để trống thì dùng NVS network_v1 | Host MQTT lấy từ NVS |
| Hotspot điện thoại | Nhập qua USB và lưu riêng trong NVS | Nhập IP hoặc tên laptop trên hotspot |

Sau khi nạp đúng app provision mới, chạy `/usr/bin/python3 firmware/scripts/provision-network.py <cổng-đã-xác-minh> --hotspot`. Khi nhận xác nhận đã lưu, nạp lại app vận hành tương ứng. Dùng hai SSID khác nhau. Thêm hotspot không sửa mật khẩu Wi-Fi nhà hay tài khoản MQTT.

Khi SSID có trong wifi.local.h, S3 và Indoor chỉ tự kết nối lại SSID đó làm Wi-Fi nhà. Không cần dò IP của ESP32 vì router cấp IP qua DHCP. WIFI HOTSPOT vẫn chọn thủ công hồ sơ phụ để thử nghiệm. Nếu SSID local để trống, thiết bị đã cấu hình tiếp tục dùng hồ sơ NVS.

App vận hành nhận lệnh qua serial USB ở 115200, kết thúc bằng xuống dòng:

- `WIFI HOTSPOT`: chọn hồ sơ hotspot đã lưu và chỉ thử lại hồ sơ này khi mất kết nối. Dùng khi cần bật/tắt hotspot để thử mà vẫn giữ Wi-Fi nhà hoạt động.
- `WIFI AUTO`: bỏ khóa hotspot, quay lại tự chọn mạng. Nếu đang nối hotspot thì giữ kết nối hiện tại.
- `WIFI STATUS`: xem chế độ và hotspot đã lưu hay chưa. Không in SSID hoặc mật khẩu.

Lựa chọn hotspot được giữ trong NVS khi dùng hồ sơ NVS. Nếu SSID local đã đặt, firmware luôn ưu tiên nó sau reboot.

## Build ba sketch vận hành từ bản clone

Sao chép và sửa firmware/include/wifi.local.h trước khi build. Dùng Arduino CLI với ESP32 core `esp32:esp32` 3.3.8. Cài các thư viện ArduinoJson 7.4.3, PubSubClient 2.8, DHT sensor library for ESPx 1.19 (header `DHTesp.h`), Adafruit GFX Library 1.13.0, Adafruit SH110X 2.1.15 và Adafruit BusIO 1.17.4. Có thể cài qua Library Manager. Đặt mật khẩu AP trong file local của S3 theo hướng dẫn trên.

Từ thư mục gốc repo:

```bash
bash firmware/arduino/build.sh s3
bash firmware/arduino/build.sh esp32
bash firmware/arduino/build.sh outdoor
```

Nếu thay board S3, đặt `SMARTHOME_PARENT_MAC` trong bản build Outdoor theo MAC Wi-Fi STA của S3 mới.
