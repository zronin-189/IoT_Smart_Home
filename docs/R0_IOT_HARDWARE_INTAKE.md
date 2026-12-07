# Phiếu thu thập thông tin tầng thiết bị — R0-IOT

**Trạng thái:** chuẩn bị trước khi có phần cứng; để trống các mục chưa biết, không tự điền linh kiện/ngưỡng/pin. Dùng để nối firmware của nhóm nhúng với MQTT/gateway hiện có.

## Tin nhắn hỏi nhóm nhúng một lần

Có thể gửi nguyên phần này cho bạn/nhóm nhúng; nếu chưa biết mục nào thì ghi `TBD`, không cần đoán:

> Để tích hợp firmware của bạn với gateway/dashboard mà không sửa sai cấu hình, cho mình xin một lần các thông tin dưới đây (không cần gửi password/token):
>
> 1. **Mô hình:** sơ đồ 4 board, board nào kết nối trực tiếp, board nào child, parent dự kiến, phòng/vị trí và chức năng từng board. Parent–child dùng giao thức gì; nếu chưa chốt thì ghi TBD.
> 2. **Phần cứng:** model chính xác và revision từng ESP32/DevKit, module/board phụ, BOM, schematic/pin map, nguồn và bảo vệ. Có OLED: model/driver, kích thước/độ phân giải, giao tiếp (I²C/SPI/khác), địa chỉ nếu I²C, node nào gắn và pin theo schematic. Có thể gửi link/tệp sơ đồ và datasheet.
> 3. **Firmware:** repo/branch/commit, framework/toolchain và lệnh build. Firmware có cấu hình/mock mode không? Có thể gửi một build chạy mô phỏng hoặc một vài mẫu payload/log đã loại thông tin riêng.
> 4. **Danh sách channel:** trên từng node có những slot cảm biến/công tắc nào; channel ID ổn định, module/model, chân/bus, đại lượng/loại, đơn vị và phạm vi dữ liệu.
> 5. **Nhận dạng module bằng mức điện áp:** firmware nhận các loại nào; tên nhãn loại trả về; ngưỡng/đơn vị/reference và hiệu chuẩn đang dùng; cách xử lý nhiễu, vùng giáp ngưỡng, debounce/hysteresis, unknown và lỗi đọc. Xin sơ đồ để xác nhận tín hiệu vào ESP32 nằm trong giới hạn GPIO/ADC và có cách ly/bảo vệ phù hợp. Gateway sẽ chỉ nhận kết quả phân loại, không tự đặt ngưỡng.
> 6. **Cắm/rút:** firmware phát hiện cắm/rút bằng field/topic nào, thời gian cập nhật dự kiến, channel ID có giữ nguyên không, trạng thái switch khi rút là gì, có feedback nào chứng minh tải thực hoạt động không? Cho xin payload ví dụ lúc boot, cắm, rút, lỗi/mismatch và cắm lại.
> 7. **Giao thức:** Device ID/Client ID, topic MQTT, schema/version, mẫu `info`, telemetry, state, command, ACK/status; ý nghĩa success/error/timeout/duplicate và `request_id`; QoS/retain nếu đã chốt. Child gửi/nhận qua parent thế nào và parent có giữ nguyên ID/ACK child không?
> 8. **Mạng và lỗi:** băng tần Wi-Fi/AP cần có, cách provisioning, mất Wi-Fi/broker/parent xử lý ra sao, local switch còn hoạt động thế nào, retry/timeout/reconnect, có OTA cho direct/child không?
> 9. **An toàn và demo:** trạng thái output khi boot/reset/mất mạng/mất nguồn; giới hạn tải/driver/cách ly; test nào đã chạy và evidence; tải nào được phép demo và ai duyệt setup điện.
> 10. **OLED:** màn hình dùng để làm gì (boot/status/debug, sensor values, xác nhận thao tác hay điều khiển cục bộ)? Màn hình nào/node nào, dữ liệu và màn hình/trang cần hiển thị, chu kỳ cập nhật, nút/encoder/touch đi kèm, hành vi khi lỗi/mất mạng? Ai tạo nội dung/driver trong firmware? Nếu chưa rõ chức năng thì ghi nguyên văn ý tưởng ban đầu và để TBD.
> 11. **Năng lượng:** chưa cần chốt bây giờ; chỉ cho biết nếu đã có meter/dữ liệu nào thì ghi, còn lại để buổi sau bàn scope và cách đo.
>
> Nếu tiện, gửi mỗi node một Node Sheet đã điền, sơ đồ, và payload mẫu. Đừng gửi Wi-Fi password, MQTT password, ThingsBoard token hay private key.

## Tóm tắt trả lời

| Mục | Trả lời / link tệp |
|---|---|
| Sơ đồ node + vai trò direct/parent/child | |
| Board/revision và BOM | |
| Firmware repo/branch/commit/build | |
| Schematic/pin map/nguồn/bảo vệ | |
| OLED: model/driver, node, giao tiếp/pins, mục đích/nội dung/UI | |
| Danh sách channel và ID | |
| Nhãn loại module + kết quả voltage detection | |
| Cắm/rút/status payload | |
| MQTT info/telemetry/state/cmd/ack mẫu | |
| Parent–child transport, timeout/retry/security | |
| Mất mạng/boot/reset/safe-state policy | |
| Demo/test evidence/owner duyệt | |
| Năng lượng | Để bàn sau; không cần quyết định trong phiếu này |

## Quyết định hiện tại

- Giữ kiến trúc baseline: ESP32 → Android gateway/Node-RED → ThingsBoard. Không dựng lại nền tảng.
- Mục tiêu tổng quát là 4 ESP32, ba node kết nối trực tiếp và một node gián tiếp qua một parent. Board mapping và link thật chưa được chốt. ESP-NOW mới là đề xuất trong roadmap, không phải quyết định.
- Owner cho biết firmware tầng dưới sẽ tự nhận dạng loại module/công tắc dựa trên mức điện áp đã định nghĩa trong firmware của nhóm nhúng. Gateway **chỉ nhận kết quả phân loại và tình trạng hiện diện**; không tự đoán ngưỡng điện áp, ADC, GPIO hoặc loại phần cứng.
- Dashboard giữ các channel slot đã đăng ký. Khi module rút ra, giữ hàng/card và báo `unplugged`/`unknown`, vô hiệu hóa điều khiển; không ẩn hoặc xóa channel khỏi dashboard. Khi cắm lại, cập nhật trạng thái trên cùng slot.
- Đo năng lượng được hoãn để thảo luận riêng. Không đưa giá trị `power` ngẫu nhiên của prototype thành số đo thật.

## Thông tin chung mô hình

| Trường | Điền khi biết |
|---|---|
| Sơ đồ node/phòng/vị trí gateway | |
| Ba node direct dự kiến | |
| Node child và parent dự kiến | |
| Giao thức/link parent–child thực tế | |
| Wi-Fi AP/SSID band và LAN reachability của từng board | |
| Người phụ trách firmware tầng dưới / repo / branch / commit | |
| Kịch bản demo dự kiến | |

## Node sheet — sao chép cho NODE01–NODE04

```yaml
node_id: TBD
room_id: TBD
role: TBD # direct | parent | child
parent_node_id: TBD
board_model_revision: TBD
firmware_repo_branch_commit: TBD
firmware_framework_version: TBD
owner: TBD
power_source_and_limits: TBD
schematic_pinmap_datasheets: TBD
display:
  type_model_driver: TBD
  resolution_interface_address: TBD
  purpose_and_screens: TBD
  update_rate_and_interaction: TBD
  pins_from_schematic: TBD
  firmware_owner: TBD
link_protocol_and_peer_mapping: TBD
channels:
  - channel_id: TBD
    physical_module_model: TBD
    expected_kind: TBD
    esp_pin_or_bus: TBD
    detected_kind_field_from_firmware: TBD
    presence_field_from_firmware: TBD
    disconnected_behavior: TBD
    safe_control_behavior: TBD
demo_status: UNKNOWN
```

## Module identification and plug/unplug contract

Thông tin nhóm nhúng cần cung cấp; gateway không tự suy ra từ số đo điện áp:

| Hạng mục | Giá trị/đường dẫn firmware tầng dưới |
|---|---|
| Các nhãn loại module mà firmware có thể phát hiện | |
| Tên field/payload báo `detected_kind` | |
| Tên field/payload báo đang cắm/rút | |
| Channel ID ổn định khi rút/cắm lại | |
| Cách firmware biểu diễn unknown, mismatch, lỗi đọc | |
| Thời điểm phát hiện và debounce/hysteresis do firmware áp dụng | |
| Payload `info`/telemetry/state mẫu khi cắm module | |
| Payload mẫu sau khi rút module | |
| Hành vi công tắc khi channel không present | |

**Quy tắc gateway/UI dự kiến:** capability đã đăng ký là slot bền; firmware cập nhật `present` và `detected_kind` cho slot đó. Channel unknown hoặc sai loại không được điều khiển từ xa. Chưa chốt field MQTT hay topic riêng cho sự kiện này; thống nhất với firmware trước khi freeze contract v1.1.

Ví dụ dưới chỉ minh họa ngữ nghĩa, không phải payload đã duyệt:

```json
{
  "channel_presence": {
    "SW01": {"present": true, "detected_kind": "switch"},
    "SW02": {"present": false, "detected_kind": null}
  }
}
```

## OLED / local display

Không suy đoán OLED chỉ để debug, hiển thị cảm biến hay điều khiển. Nhờ nhóm nhúng điền khi biết:

| Hạng mục | Trả lời / nguồn xác nhận |
|---|---|
| Màn hình gắn node nào; model, driver/controller và độ phân giải | |
| Mục đích chính; cần xem được gì khi demo hoặc khi không có mạng | |
| Nội dung/trang (node status, module detected, sensor, switch, lỗi...) và cách chuyển trang | |
| Có nút/encoder/touch? Có cho phép điều khiển tại chỗ hay chỉ hiển thị? | |
| Giao tiếp (I²C/SPI/khác), địa chỉ, pin map theo schematic | |
| Firmware nào sở hữu render/driver; gateway có cần nhận dữ liệu OLED không? | |
| Tần suất cập nhật, hành vi khi mất sensor/link, ảnh hưởng nguồn/tải | |

Nếu chỉ dùng để quan sát trạng thái cục bộ, ghi rõ dashboard Node-RED/ThingsBoard có cần cùng dữ liệu hay OLED là giao diện độc lập.

## Năng lượng — để bàn sau

Chưa có quyết định về việc đo điện của ESP32/sensor, tải sau công tắc hay cả hai; cũng chưa biết có meter hay nguồn số liệu đáng tin. Khi thảo luận, cần chốt scope, hardware meter/định mức, đơn vị, độ chính xác và coverage. Tới lúc đó, UI nên hiển thị `N/A`, không suy ra công suất từ trạng thái switch.

## Mang theo cho buổi tích hợp phần cứng

- Board/module đúng model và revision; schematic/pin map/BOM nếu có.
- Repo hoặc commit firmware tầng dưới và lệnh build.
- Payload mẫu do firmware phát ra cho node boot, từng loại module, plug/unplug, telemetry và ACK/state.
- Danh sách channel ID, nhãn loại, đơn vị và hành vi an toàn khi module không present.
- Parent/link mapping nếu nhóm đã quyết; nếu chưa, để `TBD` và không thử link vật lý.

Không cần gửi Wi-Fi password, ThingsBoard token hoặc credential vào hồ sơ này.
