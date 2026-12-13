# Kế hoạch OTA cho ba board

Ngày 2026-12-13. Đây là tài liệu chuẩn bị. Triển khai từng giai đoạn, nghiệm thu xong mới chuyển tiếp.

## Hiện trạng và phạm vi

Ba sketch vận hành nằm trong `firmware/arduino/Combined`. Chưa có luồng OTA tích hợp cho ba sketch này. Repo có mã OTA của prototype SW02 và bộ thử ESP-NOW. Dùng chúng để đối chiếu giao thức, giới hạn và kết quả thử trước đây. Xác minh phiên bản gateway đang chạy trước khi tích hợp vì workspace và Git có thể khác nhau về phần OTA cũ.

| Vai trò | Board | Đường cập nhật | Điều phối |
| --- | --- | --- | --- |
| S3 trong nhà | ESP32-S3 | Wi-Fi, tải app qua HTTP(S) | Node-RED |
| Indoor | ESP32 thường | Wi-Fi, tải app qua HTTP(S) | Node-RED |
| Outdoor | ESP32 thường | S3 chuyển app qua ESP-NOW | Node-RED → S3 |
| ThingsBoard | Cloud | Nhận trạng thái từng board | Node-RED → ThingsBoard |

## 1. S3 qua Wi-Fi từ Node-RED

- Đọc bảng phân vùng, app đang chạy, flash/PSRAM, bootloader và khả năng rollback trên đúng S3. Lưu app đang chạy và chuẩn bị quy trình phục hồi bằng USB. Chốt kích thước image theo slot thực tế.
- Chuẩn bị hai bản khác version của cùng sketch. Mỗi bản có app bin và manifest chứa vai trò, họ chip, version, kích thước, URL và SHA-256. Firmware kiểm tra đúng board/slot và dùng nguồn tải được cấu hình trước. SHA-256 kiểm tra tính toàn vẹn; xác thực nguồn tải vẫn cần thiết.
- Node-RED gửi yêu cầu qua MQTT có xác thực và ACL giới hạn board đích. Firmware tải app vào slot không chạy, kiểm tra xong mới chọn slot để boot. Thử trong LAN kiểm soát được; chốt HTTPS hoặc chữ ký firmware trước khi dùng ngoài môi trường thử. Mỗi lần chỉ cho một job.
- **Nghiệm thu:** từ Node-RED gửi một job và thấy version mới sau reboot, S3 kết nối Wi-Fi/MQTT và vẫn nhận Outdoor. Image sai board, sai hash hoặc tải gián đoạn phải giữ app cũ. Kiểm thử tự rollback riêng nếu đã xác minh bootloader hỗ trợ; nếu chưa, ghi rõ phương án USB và chưa công nhận tự rollback.

## 2. Indoor qua Wi-Fi

- Tái sử dụng manifest, giao thức MQTT và màn hình trạng thái của S3. Xác minh slot, dung lượng và bootloader riêng của ESP32 thường. Dùng app bin Indoor riêng dù hai model có thể dùng cùng cơ chế tải.
- **Nghiệm thu:** Indoor cập nhật đúng version, J3/J4 tiếp tục gửi trạng thái, DHT11 hoặc Opto hoạt động. Thử gửi nhầm image S3 để xác nhận Indoor từ chối trước khi ghi. Kiểm thử chuyển dự phòng rồi về Internet sau reboot.

## 3. Outdoor qua ESP-NOW

- S3 tải và kiểm tra image Outdoor. Dùng truyền theo từng phần có ID job, số thứ tự, ACK, timeout và số lần gửi lại hữu hạn. Đối chiếu mã SW02 cũ trước khi chọn kích thước phần. Outdoor chỉ ghi slot không chạy và chỉ chọn boot sau khi xác minh đủ byte và SHA-256.
- Trong lúc truyền, giữ kênh đã bắt được. Nếu mất liên lạc hoặc S3 đổi chế độ, hủy job sau timeout và cho Outdoor trở lại cơ chế dò kênh. Bản đầu thử gửi lại từ đầu sau gián đoạn. Chỉ bổ sung tiếp tục từ phần đã nhận nếu thời gian thử cho thấy cần.
- **Nghiệm thu:** Outdoor cập nhật đúng version, trở lại ESP-NOW không cần reset tay, J3/J4 tiếp tục hoạt động. Thử mất liên lạc giữa lượt truyền và xác nhận firmware cũ vẫn chạy, rồi thử lại một lượt đầy đủ. Đo thời gian từ lúc bắt đầu đến khi board online lại bằng log.

## 4. Đưa trạng thái lên ThingsBoard

- Sau khi ba đường cập nhật đạt, Node-RED gửi trạng thái về đúng thiết bị `S3_indoor`, `base_indoor`, `base_outdoor`. Dùng chung các trường `ota_job_id`, `ota_status`, `ota_percent`, `ota_target_version`, `ota_running_version` và `ota_error`.
- Giữ nút khởi chạy ở Node-RED. Dashboard ThingsBoard chỉ hiển thị tiến độ, kết quả và version đang chạy.
- **Nghiệm thu:** đối chiếu cùng ID job ở Node-RED và Latest Telemetry. Phần trăm 100 chỉ nghĩa là truyền xong. Chỉ báo thành công khi board reboot, xác nhận version và trở lại hoạt động.

## Quy tắc chuyển giai đoạn

Đạt nghiệm thu một board trước khi nạp board tiếp theo. Giữ NVS và bảng phân vùng trong các lượt OTA thử. Nếu cần đổi bootloader hoặc partition table, lập kế hoạch phần cứng riêng. Phép thử đầu dùng bản tăng version nhỏ, kiểm tra đường khôi phục trước khi đưa thêm tính năng vào image.
