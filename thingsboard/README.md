# ThingsBoard Cloud EU

- Import [Điều khiển + Opto](ports-dashboard.json) để giám sát sáu cổng, điều khiển công tắc và xem DHT11. Đây là bản xuất trực tiếp từ dashboard đã lưu quy tắc ẩn nút và Opto `N/A`.
- Import [OTA ba board](s3-ota-demo-dashboard.json) để theo dõi phiên bản hiện tại mô phỏng và phiên bản GitHub. Thao tác demo thực hiện trên Node-RED.
- Khi import vào tenant khác, gán lại nguồn dữ liệu và đích RPC theo ba device `S3_indoor`, `base_indoor`, `base_outdoor`. Các nút dùng `setSlotSwitch` với `{port, value}`. Thiết bị gateway chịu trách nhiệm chuyển lệnh.
- [Dashboard SW01 cũ](../archive/thingsboard/SW01-dashboard.json) dùng để tra cứu lịch sử.
