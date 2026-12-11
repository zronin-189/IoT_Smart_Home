# IoT_Smart_Home
Code ESP32 có OTA cho hệ thống nhà thông minh

Dự án dùng ESP32-S3 làm thiết bị IoT mô phỏng. Điện thoại Android dự kiến chạy Mosquitto và Node-RED trong LAN. ThingsBoard phục vụ giám sát và điều khiển từ xa qua Node-RED.

- [Roadmap triển khai](SMART_HOME_IOT_IMPLEMENTATION_PLAN.md)
- [Tiến độ và bước hiện tại](docs/PROGRESS.md)
- [Giao thức MQTT v1](docs/MQTT_PROTOCOL.md)

## Bo thử nghiệm

ESP32-S3 N16R8 có hai cổng được ghi nhãn `COM` và `USB`. Dùng `COM` cho kiểm tra UART. Máy phát triển hiện nhận cổng này ở `/dev/ttyACM0`. Kiểm tra lại cổng theo thiết bị đang kết nối trước khi nạp.

[Cấu hình PlatformIO](firmware/platformio.ini) ghim Espressif32 6.9.0 và khai báo flash 16 MB Quad SPI, PSRAM 8 MB Octal SPI. Chạy `pio run -d firmware` từ thư mục gốc để build [firmware kiểm tra](firmware/src/main.cpp). Khi chạy trên bo, log serial ở 115200 baud sẽ có thông báo boot, dung lượng flash/PSRAM và heartbeat.

## Điện thoại gateway

Điện thoại thử nghiệm là Vsmart Live 4 chạy Android 11 và có Termux 0.118.3. Kết nối điện thoại và máy tính vào cùng Wi-Fi LAN. Có thể xác minh kết nối bằng cách mở trên điện thoại một trang thử HTTP do máy tính phục vụ trên địa chỉ Wi-Fi của máy tính. Cài đặt dịch vụ gateway ở Phase 1.

## Cấu hình riêng

[Mẫu cấu hình firmware](firmware/include/secrets.example.h) chứa placeholder Wi-Fi và MQTT. Khi bước telemetry cần chúng, tạo bản cục bộ `firmware/include/secrets.local.h` và nhập thông tin trên máy phát triển. Git bỏ qua bản cục bộ này. Mẫu chưa được dùng trong firmware kiểm tra serial.
