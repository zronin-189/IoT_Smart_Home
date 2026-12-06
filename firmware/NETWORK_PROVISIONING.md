# Cấu hình mạng qua USB cho ESP32-S3

Firmware vận hành đọc một bản ghi cấu hình từ namespace NVS `smarthome`. Bản dùng để cấu hình qua USB có môi trường PlatformIO riêng. Chỉ nạp app image tương ứng trên bo đã nhận dạng, sau khi xác minh phân vùng và sao lưu theo kế hoạch dự án.

1. Build môi trường `esp32s3-n16r8-provision` và nạp app image provision vào vùng app đã xác minh.
2. Đóng serial monitor. Chạy `/usr/bin/python3 firmware/scripts/provision-network.py <cổng-COM-đã-xác-minh>` trên máy có PySerial. Điền cấu hình và nhấn RESET trên ESP32 khi công cụ yêu cầu. Hai mật khẩu được nhập ẩn.
3. Khi công cụ báo đã lưu NVS, nạp app image từ môi trường `esp32s3-n16r8` vào vùng app mà vẫn giữ nguyên NVS và bảng phân vùng. Kiểm tra nối Wi‑Fi, MQTT và telemetry.

Bản provision chỉ nhận một yêu cầu sau mỗi lần boot, trong thời hạn hai phút. Bản vận hành không nhận cấu hình qua serial. Nếu NVS thiếu cấu hình hợp lệ, bản vận hành báo cần cấu hình và dừng trước khi kết nối. NVS chưa được cấu hình mã hóa flash trong dự án này, nên cần kiểm soát quyền truy cập vật lý đến bo và bản sao lưu.
