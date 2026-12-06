# Gateway Smart Home

Runtime kiểm tra trên Android ARM64 gồm Mosquitto 2.1.4, Node.js 24.22.3, npm 12.2.3, Node-RED 5.0.10 và FlowFuse Dashboard 1.38.0. Cài gói npm bên trong thư mục gateway trên Termux bằng `npm install --save-exact node-red@5.0.10 @flowfuse/node-red-dashboard@1.38.0`.

Từ thư mục gateway trên Termux, chạy `sh scripts/configure-mqtt.sh LAN_IP` với địa chỉ IPv4 Wi-Fi của điện thoại. Script tạo cấu hình tại `mqtt/mosquitto.conf` và giữ mật khẩu trong thư mục `mqtt/` của ứng dụng. `esp` chỉ gửi telemetry cho SW01. `gateway` chỉ đọc telemetry. Broker lắng nghe ở cổng 1883 trên địa chỉ Wi-Fi được cấu hình và yêu cầu xác thực. Dùng trên LAN tin cậy.

Khi broker đang dừng, chạy `sh scripts/check-mqtt.sh` để thử gửi/nhận, xác thực và ACL. Script dừng broker thử khi kết thúc.

Chạy `sh scripts/gateway.sh start` để khởi động broker và Node-RED. Xem trạng thái bằng `sh scripts/gateway.sh status`, dừng bằng `sh scripts/gateway.sh stop`. Nếu địa chỉ Wi-Fi thay đổi, dừng gateway, chạy lại `configure-mqtt.sh` với địa chỉ mới rồi khởi động lại. Log dịch vụ nằm trong `mqtt/` trên điện thoại.

Editor mở ở `http://LAN_IP:1880/`, Dashboard telemetry ở `http://LAN_IP:1880/dashboard/telemetry`. Tài khoản là `admin`; mật khẩu được tạo khi chạy lần đầu và lưu riêng tại `mqtt/editor.password` trong Termux. Flow kiểm tra JSON từ `home/+/telemetry`, lấy Device ID từ topic và gắn timestamp khi nhận. Trong Editor, mở sidebar Debug và chọn **Telemetry đã kiểm tra**. Dashboard hiển thị `seq` mới nhất và biểu đồ nhiệt độ mô phỏng.

## ThingsBoard Cloud EU

Bật **Is gateway** cho thiết bị đại diện Node-RED trên ThingsBoard. Lưu Access Token riêng vào `mqtt/thingsboard.token` trong Termux, quyền `600`, rồi khởi động lại gateway. Node **Send to ThingsBoard Cloud EU** hiển thị `online` khi kết nối MQTT TLS thành công. Dữ liệu hiển thị trên child device `SW01`. Khi kết nối cloud gián đoạn, dashboard LAN tiếp tục cập nhật và cloud nhận mẫu mới khi kết nối lại. Mẫu thu trong thời gian offline không được gửi bù.
