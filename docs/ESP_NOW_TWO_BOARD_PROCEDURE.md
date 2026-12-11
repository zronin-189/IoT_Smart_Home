# Quy trình thử hai board ESP32 qua ESP-NOW

Cập nhật: 2026-12-09. Mapping được người dùng xác nhận: ESP32-S3 làm parent trong nhà (SW01), ESP32 thường làm child ngoài trời (SW02). Thay số MAC/cổng bằng kết quả dò thực tế mỗi lần làm lại.

## Cấu hình đã nghiệm thu

| Vai trò | Board | MAC đã đọc | Cổng nhận dạng |
|---|---|---|---|
| `INDOOR_PARENT` / SW01 | ESP32-S3 rev 0.2, flash 16 MB, PSRAM 8 MB | `98:3d:ae:ea:6b:90` | QinHeng USB `5CE5226325`, hiện `/dev/ttyACM0` |
| `OUTDOOR_CHILD` / SW02 | ESP32-D0WD-V3 rev 3.1, flash 4 MB | `fc:e8:c0:7b:8a:88` | CP2102 USB `0001`, hiện `/dev/ttyUSB0` |

MAC trên là board đã kiểm tra trong lần thử này, không phải giá trị mặc định cho board mới. Xem [`HARDWARE_INVENTORY.md`](HARDWARE_INVENTORY.md).

## Kiểm tra nhanh ESP-NOW trực tiếp

1. Cắm cả hai board; đối chiếu USB bằng `ls -l /dev/serial/by-id/`. Không chọn board theo số `/dev/ttyUSB*` hoặc `/dev/ttyACM*` nếu chưa đối chiếu adapter.
2. Dừng tạm Node-RED production bằng PM2 để nhả CP2102 `/dev/ttyUSB0` (Node-RED đang dùng cổng này cho Modbus RTU).
3. Build firmware trong `firmware/espnow-pair-test/`. Indoor parent target là `esp32-s3-devkitc-1`; outdoor child target là `esp32dev`; serial baud là 115200.
4. Trước khi ghi firmware, xác minh lại chip/MAC/cổng và giữ app-slot backup theo hướng dẫn trong `.agent/s3-pair-integration-plan.md`. Chỉ ghi app slot; không ghi bootloader, partition table, NVS, otadata hoặc eFuse.
5. Mở serial parent ở 115200. Telemetry từ child cần hiện trên parent. Gửi `OUT ON`, chờ `CMD outdoor` và ACK `ON`, sau đó gửi `OUT OFF`, chờ ACK `OFF`. So request number trong `CMD` và `ACK`.
6. Kiểm tra `STATS`: bộ đếm nhận tăng, peer đã biết và `send_failures=0` trong lượt ổn định.

Firmware pair-test mô phỏng telemetry/state; lệnh không bật chân GPIO hay tải điện thật.

## Kiểm thử Node-RED/MQTT qua serial bridge

Đây là tuyến thử laptop: Node-RED mock → Mosquitto → serial USB → parent → ESP-NOW → child; ACK/state/telemetry quay ngược về broker. Nó không chứng minh parent tự chạy Wi-Fi/MQTT.

1. Đảm bảo broker chỉ nghe trên IP LAN hiện tại, cổng 1883; nếu DHCP đổi IP, cập nhật listener và file local `gateway/mqtt/mosquitto.conf`. Không đưa mật khẩu vào lệnh, log hoặc tài liệu.
2. Dừng app production `node-red` bằng PM2 để nhả `/dev/ttyUSB0`; khởi động test runtime `smarthome-espnow-mock-nodered` trên cổng 1881.
3. Tạo flow test cô lập: `node gateway/scripts/deploy-espnow-test-flow.cjs`. Hai inject được đặt tên `MOCK ThingsBoard RPC` và `MOCK Node-RED`; các MQTT subscriber xem telemetry, ACK và state.
4. Chạy bridge từ thư mục repo, dùng CP2102 theo đường dẫn ổn định đã dò ở bước 1:

   ```sh
   NODE_PATH=/home/alberttochiro/.node-red/node_modules \
     node gateway/scripts/bridge-espnow-test.cjs \
     /dev/serial/by-id/usb-Silicon_Labs_CP2102_USB_to_UART_Bridge_Controller_0001-if00-port0
   ```

   Bridge dùng tài khoản `esp` vì ACL cho phép tài khoản đó đọc command và ghi telemetry/ACK/state. Mật khẩu chỉ được đọc từ file ignored `gateway/mqtt/esp.password`. Bridge tự dừng sau khi nhận đủ hai ACK và telemetry, hoặc hết 45 giây.

5. Khi bridge báo `BRIDGE_READY`, bấm inject ThingsBoard mock `ON`, đợi ACK; sau đó bấm inject Node-RED mock `OFF`, đợi ACK. Chấp nhận khi log có `ACK_TX` cho cả hai source và `E2E_PASS`.
6. Dừng test runtime, khởi động lại app production `node-red`; xác nhận `/flows` và `/dashboard/overview` trả HTTP 200 và Node-RED lấy lại `/dev/ttyUSB0`.

Đã nghiệm thu ngày 2026-12-08: `E2E_PASS ack_sources=node_red_mock,thingsboard_rpc_mock telemetry_samples=15`; production Node-RED được phục hồi trên cổng 1880 và broker nghe `192.168.1.10:1883`.

## Giới hạn còn lại

- `thingsboard_rpc_mock` là inject trong Node-RED, không phải RPC thật từ ThingsBoard Cloud.
- ESP32 parent pair-test chưa kết nối Wi-Fi/MQTT; laptop bridge đang thay gateway cho lượt này.
- Telemetry, temperature, humidity, power, RSSI và switch state trong firmware thử là mô phỏng. Không có tải relay/LED thật được điều khiển bởi firmware này.
- OTA status/image relay qua ESP-NOW chưa được kiểm thử/triển khai. OTA trực tiếp Wi-Fi hiện có không chứng minh OTA qua parent-child.
- Cổng/IP broker, serial numbers và MAC phải dò lại sau khi đổi máy, board, hub USB hoặc mạng.
