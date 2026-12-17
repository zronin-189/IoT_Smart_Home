# Hồ sơ bàn giao để lập roadmap cho mô hình Smart Home thực tế

**Mục đích:** cung cấp cho nhóm đang biên soạn roadmap tầng trên bối cảnh đã nghiệm thu, ranh giới giữa phần mô phỏng và mô hình thật, cùng danh sách thông tin tầng thiết bị cần thu thập. Dùng tài liệu này làm đầu vào để soạn roadmap tích hợp cảm biến/công tắc thật với gateway và ThingsBoard.

**Phân biệt phạm vi:** dự án trong repo này là prototype độc lập cho tầng ESP32 → gateway Android → ThingsBoard. Nó đã kiểm chứng phần lớn đường truyền và điều khiển bằng thiết bị ảo. Nó **chưa** phải nghiệm thu hệ thống nhà thông minh vật lý đầu cuối.

**Quy ước trạng thái:** `[đã xác minh]` có bằng chứng trong checkpoint/test hiện có; `[người dùng cung cấp]` là thông tin đã nêu trong trao đổi; `[chưa có thông tin]` không được tự suy đoán; `[chưa kiểm thử]` chưa có bằng chứng chạy thực tế.

## 1. Tóm tắt điều cần nhóm roadmap thực hiện

Hãy soạn roadmap cho **mô hình Smart Home thực của nhóm**, bắt đầu từ phần tầng dưới: cảm biến, công tắc/thực thể điều khiển, mạch công suất, MCU/firmware và cách nối vào nền tảng gateway–cloud đã thử nghiệm. Roadmap nên:

1. Ghi nhận đúng các linh kiện và sơ đồ hiện có; đánh dấu rõ phần còn thiếu thay vì tự chọn linh kiện thay nhóm.
2. Tách từng luồng cảm biến và từng loại tải/công tắc thành các bước thiết kế, triển khai và nghiệm thu có thể làm lần lượt.
3. Định nghĩa giao diện firmware–gateway ổn định, ưu tiên giữ MQTT contract hiện có hoặc nêu rõ các thay đổi cần thống nhất.
4. Có kiểm tra an toàn điện, nguồn, mức logic, cách ly và trạng thái an toàn trước khi chạy tải thật.
5. Phân biệt tiêu chí mô phỏng, bench test điện áp thấp và test trên tải thật; không dùng kết quả test tầng trên hiện tại để thay cho nghiệm thu phần cứng.
6. Giữ phạm vi gọn: không dựng lại ThingsBoard tenant/dashboard nếu không cần; nhóm hiện dùng chung tenant.

## 2. Kiến trúc tầng trên đã dựng và thử nghiệm

```text
ESP32-S3 (firmware prototype; telemetry/công tắc còn mô phỏng)
       │ Wi-Fi LAN / MQTT
       ▼
Mosquitto trên điện thoại Android / Termux
       │
       ▼
Node-RED gateway + FlowFuse Dashboard 2.0
       ├── Dashboard LAN và điều khiển tại chỗ
       └── MQTT TLS / Gateway API / RPC
                    ▼
             ThingsBoard Cloud EU
```

- `[đã xác minh: docs/PROGRESS.md]` ESP32-S3 N16R8 là board thử nghiệm; flash 16 MiB, PSRAM 8 MiB. Board được nhận ở `/dev/ttyACM0` trong lần kiểm tra gần nhất. Cổng đó là cổng COM của board theo xác nhận của người dùng.
- `[đã xác minh: docs/PROGRESS.md]` Điện thoại gateway là Vsmart Live 4, Android 11, Termux. Các phiên bản đã ghi nhận: Mosquitto 2.1.4, Node.js 24.22.3, Node-RED 5.0.10, FlowFuse Dashboard 1.38.0.
- `[đã xác minh: docs/PROGRESS.md và xác nhận người dùng]` Cloud dùng ThingsBoard Cloud EU; nhóm đang dùng chung tenant. Không đưa access token, mật khẩu Wi-Fi/MQTT hay thông tin đăng nhập vào tài liệu này.
- `[người dùng cung cấp]` Wi-Fi nhà hiện tại là 5 GHz. Trước khi chốt phương án kết nối cho thiết bị thật, cần xác nhận AP/SSID tương thích với board và xác định cách gateway/thiết bị cùng vào mạng LAN.
- `[đã xác minh: docs/PROGRESS.md]` Node-RED chạy trên điện thoại, có Dashboard LAN, các trang overview/devices/OTA/system, điều khiển local/cloud, schedule và scene.
- `[đã xác minh: docs/PROGRESS.md]` Thiết bị SW01/SW02 trong demo đều là điểm cuối mô phỏng. ESP32-S3 là phần cứng thật chạy firmware prototype, nhưng telemetry cảm biến và trạng thái switch/relay được mô phỏng bằng phần mềm.

## 3. Những gì đã làm được ở tầng trên

### Firmware và giao thức

- Firmware ESP32-S3 kết nối Wi-Fi và MQTT local, phát telemetry, thông tin/version, trạng thái online, nhận lệnh `set_switch` và trả ACK/state.
- Firmware có cấu trúc OTA hai khe và rollback-enabled bootloader. Build release hiện có đã được kiểm tra; T16 xác minh trên board trường hợp app ở `PENDING_VERIFY` rồi reset, bootloader đánh dấu app thử nghiệm `ABORTED` và quay lại app trước.
- `[chưa giải quyết]` Đường app tự gọi `verifyOta() == false` trong lần boot đầu chưa tái hiện được kết quả rollback mong muốn; không xem riêng nhánh đó là đã nghiệm thu.
- MQTT contract v1 dùng Device ID ổn định và topic dạng `home/{device_id}/{type}`. Các topic cốt lõi gồm `telemetry`, `state`, `status`, `info`, `cmd`, `ack`, `ota/cmd`, `ota/status`. Lệnh điều khiển là trạng thái đích idempotent `set_switch`, không dùng `toggle`.
- Mẫu telemetry mock hiện có các trường như `temperature`, `humidity`, `power`, `rssi`, `uptime_s`, `seq`, `simulated`; firmware mới có thể thêm `mqtt_uptime_s`. Đây là schema tham khảo/đang dùng cho prototype, không có nghĩa mọi cảm biến thực phải xuất các đại lượng này.

### Gateway và dashboard

- Mosquitto trên Termux yêu cầu xác thực và ACL; Node-RED subscribe wildcard theo Device ID, kiểm tra JSON, định tuyến lệnh, ghép ACK theo `request_id`, báo online/offline và timeout.
- Dashboard LAN có theo dõi thiết bị, điều khiển SW01, lịch, scene, OTA, log sự kiện và trạng thái kết nối local/cloud.
- Node-RED chuyển tiếp telemetry sang ThingsBoard qua Gateway API; ThingsBoard RPC có thể gửi lệnh và dashboard hiển thị state đã được thiết bị xác nhận.
- Khi cloud adapter offline, local LAN control được kiểm tra bằng mô phỏng phần mềm. Không đồng nghĩa đã rút Internet router hoặc đã kiểm chứng trên tải thật.
- Một bài soak MQTT gateway kéo dài 1 giờ có 1.772 mẫu SW01 mô phỏng, không có sequence gap/lỗi trong báo cáo. Đây là bằng chứng cho gateway + endpoint ảo, không phải độ tin cậy của cảm biến/relay thật.

### Các giới hạn nghiệm thu cần giữ nguyên khi viết roadmap mới

- `[đã xác minh: docs/TEST_PLAN.md]` T20 (tích hợp trạng thái công tắc vật lý) và T21 (gateway mất nhưng công tắc vẫn dùng độc lập) chưa chạy vì chưa có hành vi công tắc thật.
- `[chưa kiểm thử]` Failover khi Wi-Fi nhà mất và ESP32 dùng hotspot 4G của điện thoại để tới gateway/cloud vẫn đang hoãn.
- `[chưa kiểm thử]` Mất WAN router thật chưa thử; chủ dự án không thể xác nhận trạng thái router trong bài test trước.
- `[đã xác minh: docs/TEST_PLAN.md]` Kiểm tra cloud-down hiện là mô phỏng trên máy; không được ghi thành kiểm thử mất Internet toàn router.
- Các bài kiểm tra T16/T18 và điều khiển cloud/local không chứng minh an toàn điện, độ chính xác cảm biến, tuổi thọ relay hay hành vi khi mất nguồn của tải thật.

## 4. Phần tầng dưới hiện biết và chưa biết

### Đã biết

- `[đã xác minh: roadmap tầng trên]` Mục tiêu ban đầu là thay nguồn dữ liệu giả bằng dữ liệu từ firmware thực tế và thay hàm switch giả bằng tích hợp công tắc thực, đồng thời giữ gateway/cloud làm trung gian.
- `[đã xác minh: roadmap tầng trên]` Chủ ý tách logic MQTT khỏi logic GPIO/relay. Gateway chỉ xác nhận trạng thái sau phản hồi của thiết bị; cờ relay trong phần mềm tự nó không chứng minh tải điện đã đổi trạng thái.
- `[đã xác minh: người dùng và docs/PROGRESS.md]` Phần demo tầng trên hiện dùng SW01/SW02 ảo; chưa có switch/relay vật lý để nghiệm thu trong repo này.
- Board prototype là ESP32-S3 N16R8. Điều này chỉ mô tả board test hiện tại; chưa xác nhận đây sẽ là MCU/PCB cuối của từng node cảm biến/công tắc.

### Chưa được cung cấp trong hồ sơ dự án này — cần nhóm/owner điền, không tự giả định

| Hạng mục tầng dưới | Thông tin cần ghi cho từng thiết bị | Trạng thái hiện tại |
|---|---|---|
| Sơ đồ mô hình thực | Phòng/khu vực, node, kết nối dây/không dây, vị trí gateway và nguồn | Chưa có sơ đồ trong repo |
| Danh mục cảm biến | Tên/module, số lượng, đại lượng đo, dải đo, độ chính xác mong muốn, điện áp giao tiếp | Chưa có danh mục xác nhận |
| Công tắc/tải | Loại công tắc, AC/DC, điện áp/dòng tải, chế độ điều khiển, có cần dimming hay chỉ on/off | Chưa có thông số tải xác nhận |
| Phần tử đóng cắt | Relay/SSR/MOSFET/driver/module cụ thể, mức kích, cách ly, định mức và trạng thái mặc định | Chưa chốt; không suy ra từ SW01 ảo |
| MCU/node thực | Model board/SoC cho từng node, flash/PSRAM, nguồn, boot/debug | Chưa xác nhận ngoài board prototype ESP32-S3 N16R8 |
| Sơ đồ chân | GPIO, bus I2C/SPI/UART/ADC, pull-up, chân boot/strapping, xung đột ngoại vi | Chưa có pin map/schematic được xác nhận |
| Nguồn và bảo vệ | Adapter/battery, điện áp/dòng, regulator, cầu chì, bảo vệ quá dòng/quá áp, nối đất/cách ly | Chưa có dữ liệu |
| Phản hồi trạng thái | Chỉ đọc trạng thái lệnh hay có tiếp điểm phụ/dòng điện/cảm biến để xác nhận tải thực | Chưa chốt |
| Firmware tầng dưới | Framework, repo/nhánh, người phụ trách, trạng thái code, cách build/nạp và quyền sở hữu | Chưa có chi tiết bàn giao |
| Kích thước triển khai | Số phòng, số node, số lượng từng loại cảm biến/công tắc và khoảng cách | Chưa có số liệu |
| Mạng thực tế | SSID/band/AP, vùng phủ, phương án mất Wi-Fi, quyền cấu hình router/hotspot | Wi-Fi nhà 5 GHz do người dùng cung cấp; phương án failover chưa thử |
| Tiêu chí demo | Kịch bản trình bày, thời gian phản hồi, cách biểu diễn trạng thái/lỗi, tải nào được phép demo | Chưa chốt |

> Không ghi mật khẩu/credential, mã truy cập, token, hoặc dữ liệu riêng tư vào bản bàn giao. Các giá trị cần thiết để nạp thiết bị nên điền cục bộ trong cấu hình secrets.

## 5. Giao diện tích hợp đề xuất để roadmap xem xét

Đây là điểm nối đã có ở tầng trên, không phải áp đặt cấu hình phần cứng cuối:

- Giữ Device ID ổn định theo node vật lý (ví dụ `SW01`) và Client ID riêng cho từng ESP.
- Giữ telemetry theo topic `home/{device_id}/telemetry`; thêm tên trường theo sensor thật, đơn vị rõ ràng, quy ước null/invalid và timestamp/sequence phù hợp.
- Giữ `home/{device_id}/state`, `cmd`, `ack` cho thiết bị có chức năng điều khiển. ACK cần gắn `request_id`, báo thành công/lỗi và trạng thái đã áp dụng.
- Nếu cần điều khiển nhiều kênh trên cùng node, thống nhất schema multi-channel trước khi triển khai; tránh tạo một topic/flow hard-code cho mỗi relay nếu contract có thể biểu diễn theo channel ID.
- Bổ sung metadata thiết bị thật (device type, hardware revision, firmware version, sensor/channel inventory) vào `info` mà không đưa bí mật vào payload.
- Xác định xử lý khi sensor lỗi/đứt dây, giá trị ngoài dải, reboot, Wi-Fi mất, broker/gateway mất và cloud mất.
- Quyết định trạng thái tải sau reset/mất nguồn/mất mạng bằng yêu cầu an toàn của tải thật; không mặc định lấy giá trị cuối cùng từ dashboard làm hành vi an toàn.
- Nếu trạng thái vật lý quan trọng, thiết kế phản hồi đo độc lập (aux contact/current/position sensor phù hợp) thay vì coi GPIO output hoặc ACK là bằng chứng tải đã hoạt động.

## 6. Gợi ý cấu trúc roadmap tầng thực

Nhóm biên soạn có thể đổi tên/chia nhỏ theo linh kiện thật. Mỗi bước nên có: đầu vào đã xác nhận, file/sơ đồ/code thay đổi, phép kiểm tra, tiêu chí PASS/FAIL, người thực hiện và điều kiện dừng an toàn.

1. **Khảo sát và chốt cấu hình thực:** BOM, sơ đồ khối, nguồn, node, sensor, công tắc/tải, pin map và mạng.
2. **Rà soát an toàn phần cứng:** điện áp/mức logic, dòng tải, driver, cách ly, bảo vệ, default-off và kiểm tra không tải.
3. **Thử từng sensor trên bench:** driver, hiệu chuẩn/đơn vị, tần suất lấy mẫu, lọc/lỗi, serial evidence.
4. **Thử từng kênh công tắc ở mức an toàn:** trước hết chỉ logic/LED hoặc tải điện áp thấp phù hợp; xác minh boot/reset/offline/fault behavior trước tải thật.
5. **Chuẩn hóa firmware node:** tách driver sensor/actuator khỏi Wi-Fi/MQTT; device identity, cấu hình, watchdog, logging và lỗi.
6. **Nối contract MQTT:** thay trường mock bằng trường thật; kiểm tra telemetry và ACK/state từ node thật tới gateway, rồi ThingsBoard.
7. **Tích hợp nhiều node và dashboard:** registry, tên/đơn vị, online/stale, RPC/local command, xác nhận trạng thái và cách hiển thị lỗi.
8. **Kiểm thử lỗi và phục hồi:** sensor disconnect, broker/gateway restart, Wi-Fi reconnect, mất cloud, mất nguồn và OTA/recovery nếu cần.
9. **Nghiệm thu demo thực tế:** kịch bản có tải/sensor thật được duyệt, điều kiện an toàn, evidence, giới hạn đã biết và hướng dẫn vận hành.

Roadmap nên đặt các thử nghiệm có điện áp/dòng nguy hiểm sau khi thông số phần cứng và quy trình an toàn đã được xác nhận. Không đưa thao tác nối điện lưới trực tiếp vào hướng dẫn chung nếu thiết kế chưa được người có chuyên môn kiểm tra.

## 7. Mẫu thông tin cần nhóm điền trước khi chốt roadmap

Sao chép bảng dưới cho **mỗi loại node**; không cần chia sẻ mật khẩu hoặc token.

| Trường | Giá trị nhóm cung cấp |
|---|---|
| Tên node / Device ID dự kiến | |
| Chức năng (đo gì / điều khiển gì) | |
| Model chính xác của board/MCU | |
| Module cảm biến/driver/relay và revision | |
| Điện áp cấp và mức logic | |
| Tải điều khiển (AC/DC, V, A, công suất; nếu có) | |
| Sơ đồ đấu nối / link tệp schematic | |
| GPIO/bus dự kiến và pin map đã xác minh | |
| Số lượng node và vị trí lắp | |
| Trạng thái hiện tại: ý tưởng / đã mua / đã đấu / đã chạy | |
| Code/repo/nhánh và framework hiện tại | |
| Cách xác nhận giá trị cảm biến hoặc trạng thái tải đúng | |
| Yêu cầu khi boot, mất mạng, mất nguồn, sensor/actuator lỗi | |
| Kịch bản demo và tiêu chí nghiệm thu | |
| Người phụ trách phần cứng/firmware | |

## 8. Gói tài liệu nên gửi cho người soạn roadmap

1. File này: `docs/REAL_SYSTEM_ROADMAP_HANDOFF.md`.
2. Roadmap tầng trên hiện hành: `archive/SMART_HOME_IOT_IMPLEMENTATION_PLAN.md`.
3. Contract MQTT: `docs/MQTT_PROTOCOL.md`.
4. Trạng thái và giới hạn nghiệm thu: `docs/PROGRESS.md`, `docs/TEST_PLAN.md`.
5. Sau khi có: sơ đồ mô hình thực, BOM/datasheet, schematic/pin map đã xác nhận, ảnh setup bench và repo firmware tầng dưới.

### Yêu cầu đầu ra cho nhóm roadmap

- Một roadmap theo phase/step, chỉ rõ phụ thuộc giữa cảm biến, mạch công suất, firmware và tích hợp tầng trên.
- Danh sách thông tin còn thiếu/giả định và ai cần xác nhận từng mục.
- Mỗi bước có tiêu chí nghiệm thu đo được và bằng chứng cần lưu.
- Đánh dấu riêng bước có rủi ro điện/hardware, không trộn mô phỏng với thực nghiệm.
- Giữ nguyên hoặc đề xuất phiên bản hóa rõ ràng cho MQTT contract và Device ID.
- Không tuyên bố test tầng trên hiện tại là nghiệm thu relay/sensor hoặc mất mạng ngoài đời.

## 9. Nguồn nội bộ và lần cập nhật

- `archive/SMART_HOME_IOT_IMPLEMENTATION_PLAN.md`: mục tiêu, kiến trúc, contract và các giả định tầng trên.
- `docs/MQTT_PROTOCOL.md`: schema/topic MQTT đang dùng.
- `docs/PROGRESS.md`: lịch sử triển khai và trạng thái checkpoint.
- `docs/TEST_PLAN.md`: ma trận kiểm thử, evidence và các giới hạn chưa nghiệm thu.
- Tài liệu này chỉ tổng hợp thông tin có trong repo và xác nhận của người dùng; các mục tầng dưới chưa có hồ sơ được giữ là chưa xác nhận.

**Cập nhật:** 2026-12-07.
