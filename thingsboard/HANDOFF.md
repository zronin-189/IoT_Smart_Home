# Dữ liệu để cập nhật ThingsBoard

## Ba sketch đang dùng

- [S3.ino](../firmware/arduino/Combined/S3/S3.ino) · ESP32-S3 trong nhà. Hai cổng riêng, MQTT tới gateway và chuyển tiếp ESP-NOW cho Outdoor.
- [Indoor.ino](../firmware/arduino/Combined/Indoor/Indoor.ino) · ESP32 thường trong nhà. Hai cổng riêng, MQTT trực tiếp tới gateway khi broker sẵn sàng.
- [Outdoor.ino](../firmware/arduino/Combined/Outdoor/Outdoor.ino) · ESP32 thường ngoài trời. Hai cổng riêng, ESP-NOW `NODE_2` qua S3.
- Build Arduino CLI với ESP32 core 3.3.8; các app đã nạp đúng MAC và esptool xác nhận hash. Ba sketch nằm cùng thư mục `Combined/common` và dùng phần khai báo dùng chung trong repo. `archive/code_ref/` là nguồn tham chiếu cho chế độ dự phòng.
- Indoor đã được người dùng xác nhận điều khiển và thấy Opto khi gạt cơ. Outdoor J3 đã có mẫu DHT11 thật trên Node-RED. Điều khiển đèn/quạt và Opto của S3 và Outdoor chưa nghiệm thu với module thật sau lần nạp mới.

## Sáu định danh bất biến theo cổng

- ESP32 thường trong nhà: `INDOOR_ESP32_J3`, `INDOOR_ESP32_J4`.
- ESP32-S3 trong nhà: `INDOOR_S3_J3`, `INDOOR_S3_J4`.
- ESP32 thường ngoài trời: `OUTDOOR_ESP32_J3`, `OUTDOOR_ESP32_J4`.

Cùng một cổng có thể nhận nhiều loại module khi cắm lại. Loại module là thuộc tính động. ADC **500–900** nhận đèn (`module_type=light_switch`), **1000–1400** nhận quạt (`fan_switch`), **1500–1900** nhận DHT11. Hai loại công tắc dùng chung `module_kind=switch` và cùng lệnh nguồn Bật/Tắt.

## MQTT nội bộ

Thay `<slot>` bằng một trong sáu ID.

- `home/<slot>/status`: `online`, `board_id`, `port`, `module_kind`, `module_type` (nếu có).
- `home/<slot>/telemetry`: `schema_version=2`, `board_id`, `module_id`, `port`, `module_kind`, `simulated=false`, `seq`, `uptime_s`, `rssi`. Với công tắc: `opto`, `switch_state`, `commanded_state` là boolean. Với DHT11 có mẫu: `temperature` (°C), `humidity` (%). Flow có thể xuất lên cloud dưới dạng `dht11_temperature`, `dht11_humidity`.
- `home/<slot>/cmd`: ví dụ `{"request_id":"tb-123","action":"set_switch","value":true}`. Tắt dùng `false`.
- `home/<slot>/state`: `switch_state` là trạng thái phản hồi Opto và `commanded_state` là trạng thái yêu cầu.
- `home/<slot>/ack`: đối chiếu `request_id`; dùng `success`, `switch_state` khi thành công, hoặc `error` như `board_offline`, `module_not_switch`, `feedback_mismatch` khi thất bại.

## Mapping ThingsBoard hiện tại

ThingsBoard EU đang dùng gateway device `Test` (`7460ef90-f17a-11f1-bdc8-3b9a6d1ab772`). Tenant đang dùng 4/5 suất device. Sáu cổng được gom vào telemetry của gateway `Test`, không tạo thêm device con.

- Mỗi slot dùng tiền tố ID viết thường, ví dụ `outdoor_esp32_j3_`, cộng với `online`, `status`, `module_kind`, `module_type`, `opto`, `switch_state`, `commanded_state`, `dht11_temperature`, `dht11_humidity`, `last_ack_request_id`, `last_ack_success`, `last_ack_switch_state`, `last_ack_error`.
- Trạng thái cổng là `Mất kết nối` khi board offline, `Chưa nhận trạng thái` khi board vừa kết nối, `Trống` khi cổng online nhưng chưa cắm module, và loại module khi cắm. Nút Bật/Tắt chỉ cho phép gửi RPC khi telemetry gần nhất nhận diện module là `switch`. ACK được ghi lên telemetry sau khi Node-RED nhận phản hồi từ ESP.
- Dashboard có ba nhóm theo board, mỗi nhóm J3/J4, mỗi slot có trạng thái, nút Bật/Tắt và đồ thị nhiệt độ °C/độ ẩm %. Dashboard `Smart Home` cũ được giữ nguyên.
- RPC dashboard gọi Gateway Device API `setSlotSwitch` với `{"slot":"INDOOR_ESP32_J3","value":true}`. Adapter định tuyến qua `createSwitchControl` để gửi `home/<slot>/cmd`, đợi ACK ESP, ghi trạng thái ACK lên telemetry của gateway và trả phản hồi RPC.
- Luồng Gateway API cũ (`v1/gateway/telemetry` và `v1/gateway/rpc`) cho `SW01`/`SW02` vẫn được giữ để dashboard Smart Home cũ không mất chức năng.

## Nghiệm thu khi cập nhật cloud

1. Đọc lại dashboard sáu cổng từ tenant, xác nhận đủ ba board và sáu cổng, entity `Test`, giữ dashboard `Smart Home`.
2. Kiểm tra DHT11 thật trên cổng đã cắm. Đối chiếu nhiệt độ, độ ẩm với Node-RED và telemetry ThingsBoard.
3. Thử Bật/Tắt ở các cổng switch đang có module. Đối chiếu ACK, trạng thái và Opto. Gạt công tắc cơ để kiểm tra cập nhật ngược.
4. Rút module và tắt nguồn board riêng. Xác minh phân biệt `Trống` với `Mất kết nối`, đồng thời khóa RPC trên cổng offline hoặc không phải switch.
