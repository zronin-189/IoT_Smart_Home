# Giao thức MQTT local v1

Đặc tả ban đầu theo [roadmap, mục 6](../SMART_HOME_IOT_IMPLEMENTATION_PLAN.md#6-communication-contract--giao-thức-chung-v1). Gateway và firmware sẽ triển khai lần lượt theo phase. `SW01` là Device ID mặc định của bo mô phỏng. Mỗi thiết bị có Device ID ổn định và MQTT Client ID duy nhất. Node-RED có thể subscribe `home/+/telemetry` để nhận nhiều thiết bị.

## Topic và chính sách gửi

- ESP → gateway, QoS 0, không retain: `home/{device_id}/telemetry`.
- ESP → gateway, QoS 1, retain: `home/{device_id}/state`, `home/{device_id}/status`, `home/{device_id}/info`.
- ESP → gateway, QoS 1, không retain: `home/{device_id}/ack`, `home/{device_id}/ota/status` cho kết quả OTA. Tiến độ OTA có thể dùng QoS 0.
- Gateway → ESP, QoS 1, không retain: `home/{device_id}/cmd`, `home/{device_id}/ota/cmd`.

QoS là mục tiêu. Ghi lại QoS quan sát được khi chọn và kiểm thử MQTT client.

## Payload ví dụ

`telemetry`

```json
{"schema_version":1,"seq":42,"temperature":28.5,"humidity":65.2,"power":12.5,"rssi":-52,"uptime_s":120,"simulated":true}
```

`info` được publish khi MQTT subscribe thành công; message retained mô tả firmware/device.

```json
{"schema_version":1,"device_type":"smart_switch","hardware_id":"esp32s3-n16r8","firmware_version":"1.0.0","mock":true}
```

`status` được publish khi MQTT subscribe thành công và định kỳ mỗi 15 giây; message retained có uptime/RSSI/version. LWT retained dùng `{"online":false}` khi broker phát hiện client mất kết nối.

```json
{"online":true,"uptime_s":120,"rssi":-52,"firmware_version":"phase4-dev"}
```

`state` khi có lệnh tương ứng; có thể bỏ `request_id` khi boot hoặc reconnect.

```json
{"switch_state":true,"request_id":"cmd-001","source":"local_dashboard"}
```

`cmd`

```json
{"request_id":"cmd-001","action":"set_switch","value":true,"source":"local_dashboard"}
```

`source` ghi nguồn yêu cầu để gateway đưa vào log và state; các nguồn hiện dùng gồm `local_dashboard`, `daily_schedule`, `local_scene` và `thingsboard_rpc`.

`ack`

```json
{"request_id":"cmd-001","success":true,"switch_state":true}
```

`ota/cmd` kiểm tra bản mới và `ota/cmd` cài phiên bản đích là hai lệnh riêng.

```json
{"request_id":"ota-check-001","action":"check"}
```

```json
{"request_id":"ota-install-001","action":"install","target_version":"1.1.0"}
```

`ota/status`

```json
{"request_id":"ota-check-001","status":"available","current_version":"1.0.0","latest_version":"1.1.0"}
```

## Quy tắc xử lý

- Kiểm tra JSON, Device ID, phiên bản schema khi trường này có mặt, action và kiểu dữ liệu. `set_switch.value` là boolean và biểu thị trạng thái đích.
- Gateway tạo `request_id` duy nhất và chỉ giữ một lệnh chờ trên mỗi thiết bị trong MVP. ESP xử lý an toàn khi nhận lặp và phản hồi sau khi áp dụng lệnh hoặc phát hiện lỗi. Gateway hiển thị `timeout` khi thiếu phản hồi.
- ESP dùng phiên MQTT không tích lũy lệnh khi offline trong MVP. Sau reconnect, ESP publish lại `info`, `state`, `status`. Gateway dùng `last_seen` và trạng thái kết nối broker để phát hiện dữ liệu cũ; trạng thái trên UI dựa vào phản hồi xác nhận của ESP.
- Gateway gắn thời điểm nhận nếu ESP chưa có đồng hồ đồng bộ. `uptime_s` đo thời gian từ lúc boot và `seq` có thể quay về đầu sau reboot. Nhiệt độ, độ ẩm và công suất trong mock là giá trị mô phỏng; RSSI và uptime lấy từ thiết bị.
- Device ID dài 1–32 ký tự ASCII gồm chữ, số, `_` hoặc `-`; firmware dùng ID đó trong topic và MQTT Client ID. Mặc định trên board hiện tại là `SW01`.

- Từ firmware 1.2.0, telemetry có thể gửi thêm `mqtt_uptime_s`, số giây kể từ lần MQTT sẵn sàng gần nhất. Giá trị là số nguyên không âm và không lớn hơn `uptime_s`. Gateway giữ trường này khi chuyển tiếp telemetry.
