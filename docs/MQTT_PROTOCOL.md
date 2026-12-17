# Giao thức MQTT local v1

Đặc tả ban đầu theo [roadmap, mục 6](../archive/SMART_HOME_IOT_IMPLEMENTATION_PLAN.md#6-communication-contract--giao-thức-chung-v1). Gateway và firmware sẽ triển khai lần lượt theo phase. `SW01` là Device ID mặc định của bo mô phỏng. Mỗi thiết bị có Device ID ổn định và MQTT Client ID duy nhất. Node-RED có thể subscribe `home/+/telemetry` để nhận nhiều thiết bị.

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

## Draft multi-channel v1.1 (R0-IOT; CHƯA ĐÓNG BĂNG)

Roadmap tích hợp mới nằm tại [`REAL_SMART_HOME_IMPLEMENTATION_ROADMAP.md`](../REAL_SMART_HOME_IMPLEMENTATION_ROADMAP.md), mục 10. Contract v1 phía trên vẫn được giữ cho endpoint cũ. Hiện firmware/Node-RED v1 yêu cầu telemetry phẳng và chỉ điều khiển một `switch_state`; chúng chưa hiểu payload dưới đây. Gateway cần dual parser/router trước khi onboard node đa kênh. Không đổi firmware prototype hoặc endpoint SW01/SW02 trong bước này.

Ví dụ draft dưới đây dùng `schema_version: "1.1"` cho thông điệp mới; đây là revision riêng để gateway phân biệt ngữ nghĩa channel, không phải firmware hiện hành. Channel ID chỉ duy nhất trong phạm vi Device ID. Tên node, sensor, phòng, số channel và parent trong ví dụ là fixture mock, không phải BOM/cấu hình phần cứng.

`info` công bố khả năng đã đăng ký; gateway chỉ chấp nhận Device ID/parent đã có trong registry allowlist:

```json
{"schema_version":"1.1","device_id":"NODE04","capability_revision":1,"device_type":"mixed_board","hardware_revision":"MOCK","firmware_version":"mock-0.1","connection_type":"indirect","parent_id":"NODE02","capabilities":{"switches":[{"id":"SW01","name":"Switch 1"},{"id":"SW02","name":"Switch 2"}],"sensors":[{"id":"TEMP01","type":"temperature","unit":"°C"},{"id":"HUM01","type":"humidity","unit":"%RH"}],"energy":[]}}
```

**Draft presence extension (chưa được firmware owner xác nhận):** `channel_presence` là field tùy chọn trong `info`, ánh xạ channel ID đã khai báo tới `present` và nhãn `detected_kind` do firmware tầng dưới nhận dạng. Gateway không nhận raw voltage để tự phân loại, không tự đặt ngưỡng và không thêm/xóa capability khi module cắm/rút. Khi vắng mặt, channel giữ nguyên slot; dashboard hiển thị `unplugged`/`unknown` và khóa điều khiển. Loại phát hiện khác loại capability được đánh dấu `type_mismatch` và cũng khóa điều khiển. Cần chốt tên field, enum và nhịp cập nhật với nhóm firmware trước khi freeze.

Ví dụ ngữ nghĩa minh họa, chưa phải payload firmware đã duyệt:

```json
{"channel_presence":{"SW01":{"present":true,"detected_kind":"switch"},"SW02":{"present":false,"detected_kind":null}}}
```

`telemetry` chứa sample theo channel, sequence trong một `boot_id` và chất lượng rõ ràng; không giả số đo cho sensor lỗi:

```json
{"schema_version":"1.1","boot_id":"boot-01","seq":42,"simulated":true,"sensors":{"TEMP01":{"value":28.5,"quality":"valid"},"HUM01":{"value":null,"quality":"invalid"}}}
```

Draft semantics: message có thể là partial sample; channel bị bỏ qua nghĩa là không có sample mới, không xóa giá trị trước. `{value:null, quality:"invalid"}` là sample mới bị lỗi đo. Timestamp dùng receive time của gateway tới khi board có thời gian tin cậy; `seq` chỉ so trong cùng `boot_id`. Các quyết định này cần EMB/IOT xác nhận trước freeze.

Lệnh, ACK và state được giới hạn theo switch channel đã khai báo:

```json
{"schema_version":"1.1","request_id":"cmd-0042","action":"set_switch","channel_id":"SW02","value":true,"source":"local_dashboard"}
```

```json
{"schema_version":"1.1","request_id":"cmd-0042","channel_id":"SW02","success":true,"switch_state":true}
```

```json
{"schema_version":"1.1","boot_id":"boot-01","state_seq":7,"switches":{"SW01":false,"SW02":true},"request_id":"cmd-0042"}
```

`gateway/mqtt-contract.js` kiểm tra draft và legacy payload; `node gateway/scripts/check-r0-iot-contract.cjs` là checker thuần cục bộ. `gateway/r0-iot-mock.js` kiểm tra allowlist/parent mapping và route fixture, nhưng draft vẫn chưa được duyệt bởi thành viên nhúng nên chưa đóng băng hoặc triển khai lên gateway/ThingsBoard. Timeout/deadline qua parent link và channel ownership khi cập nhật capability vẫn cần chốt/test ở bước sau.

Mapper ThingsBoard draft nằm ở `gateway/thingsboard-multi.js`; dạng topic/payload sử dụng Gateway MQTT API (`v1/gateway/connect`, `v1/gateway/attributes`, `v1/gateway/telemetry`, `v1/gateway/rpc`). Checker chỉ so payload ở local, chưa gửi dữ liệu lên tenant nhóm. Xem [ThingsBoard Cloud EU Gateway API](https://thingsboard.io/docs/paas/eu/reference/gateway-api/) trước khi đổi mapping/API.
