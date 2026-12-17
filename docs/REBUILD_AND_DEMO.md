# Khôi phục gateway và dashboard

1. Cài Node-RED, FlowFuse Dashboard, MQTT và cấu hình broker theo [hướng dẫn gateway](../gateway/README.md). Dùng [settings.js.example](../gateway/settings.js.example) làm mẫu cho cấu hình runtime. Tạo cấu hình kết nối riêng trên máy chạy dịch vụ.
2. Trên runtime mới, dùng [flows.json](../gateway/flows.json) làm flow khi khởi động **hoặc** import file đó vào Node-RED Editor và deploy một lần. Với runtime đã có SmartHome, sao lưu rồi thay các tab tương ứng để tránh hai bộ điều khiển chạy song song.
3. Trên ThingsBoard Cloud EU, vào **Monitor → Dashboards → Add dashboard → Import dashboard**. Import [Điều khiển + Opto](../thingsboard/ports-dashboard.json) và [OTA ba board](../thingsboard/s3-ota-demo-dashboard.json). Nếu đổi tenant, gán lại nguồn dữ liệu và đích RPC theo [hướng dẫn ThingsBoard](../thingsboard/README.md).
4. Kiểm tra trang thiết bị, lịch sử DHT11 và OTA trên Node-RED. Chọn **Kiểm tra cập nhật** để đọc manifest trên nhánh `OTA`. **Cập nhật mô phỏng** chỉ đổi telemetry demo. Kiểm tra dashboard ThingsBoard nhận đúng cặp phiên bản.
