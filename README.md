# SmartHome · Dashboard Node-RED từ xa

Cấu hình này dùng với gateway SmartHome đang chạy Node-RED tại `127.0.0.1:1880`. Ngrok kết nối vào proxy loopback tại `127.0.0.1:12720`. Proxy chỉ cho qua các đường dẫn dưới `/dashboard/` và hỗ trợ Socket.IO. Node-RED Editor và Admin API dùng trong mạng nội bộ.

## Thiết lập trên máy gateway

1. Cài Node.js (bản LTS đang được hỗ trợ) và ngrok. Đảm bảo các lệnh `node` và `ngrok` nằm trong `~/.local/bin`, `/usr/local/bin` hoặc `/usr/bin`. Đăng nhập ngrok bằng hướng dẫn của tài khoản. Giữ token trong cấu hình riêng của ngrok.
2. Từ thư mục gói này, chép proxy và chính sách mẫu vào thư mục riêng.

   ```sh
   target="$HOME/.local/share/smarthome-dashboard"
   install -d -m 700 "$target"
   install -m 600 proxy.cjs "$target/"
   if [ ! -e "$target/ngrok-policy.yml" ]; then
       install -m 600 ngrok-policy.example.yml "$target/ngrok-policy.yml"
   fi
   ```

3. Sửa `ngrok-policy.yml` trong thư mục riêng và điền đúng các email Google được phép. Tạo tệp riêng `ngrok.env` cùng thư mục, quyền `600`, với nội dung bên dưới. Thay tên miền mẫu bằng địa chỉ HTTPS ngrok đã gán cho tài khoản.

   ```ini
   SMART_HOME_NGROK_URL=https://your-assigned-name.ngrok-free.dev
   ```

4. Cài hai dịch vụ người dùng và bật chạy lúc khởi động.

   ```sh
   units="$HOME/.config/systemd/user"
   install -d "$units"
   install -m 644 smarthome-remote-proxy.service smarthome-remote-ngrok.service "$units/"
   systemctl --user daemon-reload
   systemctl --user enable --now smarthome-remote-proxy.service smarthome-remote-ngrok.service
   loginctl enable-linger "$(id -un)"
   ```

   Nếu hệ thống yêu cầu xác thực, quản trị viên máy phải bật Linger. Node-RED có cấu hình khởi động riêng. Cổng 12720 và địa chỉ ngrok cần còn trống khi khởi chạy hai dịch vụ.

## Kiểm tra

- `systemctl --user is-enabled smarthome-remote-proxy.service smarthome-remote-ngrok.service` trả `enabled` cho cả hai.
- `loginctl show-user "$(id -u)" -p Linger` trả `Linger=yes` nếu dịch vụ cần hoạt động trước lúc đăng nhập.
- `curl -i http://127.0.0.1:12720/dashboard/devices` trả HTTP 200. `curl -i http://127.0.0.1:12720/flows` trả HTTP 404.
- Mở đường dẫn HTTPS kết thúc bằng `/dashboard/devices` từ ngoài LAN. Địa chỉ đã cấp quyền đi qua Google OAuth và thấy dữ liệu. Địa chỉ ngoài danh sách nhận HTTP 403.
- Sau khi đổi danh sách riêng, chạy `systemctl --user restart smarthome-remote-ngrok.service` để nạp lại. Ngrok Free giới hạn ba danh tính OAuth hoạt động mỗi tháng.

Nguồn tham khảo [ngrok Free](https://ngrok.com/docs/pricing-limits/free-plan-limits) và [giới hạn theo email OAuth](https://ngrok.com/docs/gateway/traffic-policy/examples/oauth-protection).
