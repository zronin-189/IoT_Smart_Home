# REAL SMART HOME — Roadmap tích hợp hệ thống thực dành cho AI Agent

**Phiên bản:** 0.2 — cập nhật kiến trúc 4 node, roadmap có điều kiện, 07/12/2026  
**Nguồn:** `REAL_SYSTEM_ROADMAP_HANDOFF.md` (07/12/2026) và `SMART_HOME_IOT_IMPLEMENTATION_PLAN.md` (roadmap prototype); bổ sung yêu cầu của owner ngày 07/12/2026 về 4 ESP32, topology 3 trực tiếp + 1 gián tiếp, board khác cấu hình và dashboard phân cấp.  
**Phạm vi:** kế thừa prototype ESP32 → Android gateway → ThingsBoard; tích hợp thiết bị vật lý, kiểm thử và nghiệm thu mô hình thực. Không phải kế hoạch xây lại tầng IoT.  
**Trạng thái:** chưa thực thi bản 0.2; cấu trúc logic 4 node đã được owner cung cấp, chưa có BOM, schematic, pin map và firmware tầng dưới đã xác nhận. Các tiêu chí mới dưới đây là đề xuất, không phải kết quả test.

## 1. Mục tiêu và ranh giới trách nhiệm

- Thành viên nhúng (EMB): chọn/chốt linh kiện cùng nhóm, sơ đồ, nguồn và bảo vệ, driver, GPIO, logic công tắc vật lý, hành vi an toàn, bench test. Không chuyển trách nhiệm xác nhận an toàn phần cứng cho agent.
- Thành viên IoT (IOT): MQTT contract, gateway adapter, registry, dashboard, ThingsBoard RPC, OTA management, quan sát lỗi, kiểm thử đường truyền.
- Cả hai (TEAM): thống nhất interface, Device ID, trạng thái an toàn, kịch bản demo, kiểm thử đầu cuối. Người có chuyên môn điện (REVIEWER) duyệt thiết kế và quy trình có điện áp/dòng nguy hiểm.
- Agent: đọc repo, sinh code/config/script/test/documentation, build và kiểm thử trong môi trường được phép; hướng dẫn thao tác thủ công có điều kiện, không tuyên bố đã test vật lý nếu chỉ mô phỏng.
- Không chọn sensor, relay, revision MCU, GPIO, tải, nguồn hay phân bổ linh kiện thay nhóm. Số lượng mục tiêu hiện là 4 node; DevKit V1 thường là giả định thiết kế do owner cung cấp, phải kiểm tra board/module thật. Không mở rộng tính năng vượt nhu cầu demo khi đường truyền vật lý chưa ổn định.

## 2. Baseline phải bảo toàn

Thông tin dưới đây được báo cáo trong hồ sơ bàn giao; agent phải đối chiếu repo và evidence trước khi ghi nhận là đã tự xác minh.

| Hạng mục | Baseline báo cáo | Quyết định |
|---|---|---|
| Board prototype | ESP32-S3 N16R8, flash 16 MiB, PSRAM 8 MiB; từng nhận `/dev/ttyACM0` | Giữ để regression; không suy ra board cuối hoặc cổng hiện tại |
| Gateway | Vsmart Live 4, Android 11, Termux; Mosquitto 2.1.4, Node.js 24.22.3, Node-RED 5.0.10, FlowFuse Dashboard 1.38.0 (phiên bản ghi nhận) | Giữ nguyên nếu chạy ổn; không tự nâng cấp |
| Cloud | ThingsBoard Cloud EU, tenant chung, MQTT TLS/Gateway API/RPC | Tái sử dụng; không tạo tenant hoặc xóa dashboard |
| MQTT | Contract v1, xác thực/ACL, wildcard, ACK theo request_id | Giữ tương thích; xác minh contract thực trong repo |
| Dashboard | Overview/devices/OTA/system, lịch, scene, local/cloud, log | Mở rộng theo metadata thật, không xây lại |
| Endpoint | SW01/SW02 mô phỏng; ESP32-S3 chạy firmware prototype | Tách ID demo và ID thực trong thời gian chuyển đổi |
| Soak | 1 giờ, 1.772 mẫu SW01 mô phỏng, không sequence gap/lỗi theo báo cáo | Chỉ là evidence prototype |
| OTA | T16 reset app PENDING_VERIFY → ABORTED → app trước đã được báo cáo; verifyOta()==false lần boot đầu chưa giải quyết | Không đánh dấu toàn bộ rollback PASS |
| Network | Cloud-down mới mô phỏng; WAN router thật, hotspot 4G failover chưa thử; Wi-Fi nhà được mô tả 5 GHz | Xác nhận AP/band tương thích trước triển khai |
| Physical | T20, T21 chưa chạy | Mở lại khi có công tắc vật lý |

## 3. Kiến trúc mục tiêu

### 3.1 Topology 4 node — yêu cầu đã cung cấp

```text
ThingsBoard Cloud EU (4 logical devices)
               ↕ MQTT TLS / Gateway API / RPC
Android: Mosquitto ↔ Node-RED ↔ Local Dashboard
               ↕ Wi-Fi LAN / MQTT (3 clients)
       ┌───────┼───────────┐
     NODE01   NODE02      NODE03
     Board 1  Board 2     Board 3
               ↕ Link nội bộ hai chiều (đề xuất ESP-NOW)
              NODE04
              Board 4
```

| ID tạm | Vai trò | Transport | Board |
|---|---|---|---|
| NODE01 | Direct endpoint | Wi-Fi/MQTT | TBD inventory |
| NODE02 | Direct endpoint + forwarder | Wi-Fi/MQTT + link child | TBD inventory |
| NODE03 | Direct endpoint | Wi-Fi/MQTT | TBD inventory |
| NODE04 | Child endpoint | Link qua parent; không có MQTT trực tiếp | TBD inventory |

- NODE01–04 và NODE02 làm parent chỉ là định danh/phân công minh họa, không tự gán vào board thật. Chốt mapping với EMB. Owner yêu cầu 4 ESP32, 3 kết nối gateway trực tiếp, 1 thông qua một trong 3; giao thức link nội bộ chưa được nhóm chốt. ESP-NOW là lựa chọn ưu tiên để khảo sát, không phải kết quả triển khai. Không cần mesh động, route discovery đa hop hay HA parent cho demo hiện tại.
- Mỗi MCU quản lý một board riêng; có board chỉ công tắc, board có sensor (DHT11/quang trở được nêu làm ví dụ), hoặc hỗn hợp. Số lượng, mapping phòng, loại tải, mạch đo điện chưa xác nhận. Không ép mọi board có temperature, humidity hoặc power.
- Gateway nhìn thấy **4 logical devices nhưng 3 MQTT client vật lý**. NODE04 phải có Device ID, capability, telemetry, state, last_seen, ACK, lịch sử và entity ThingsBoard riêng. Không gộp vào NODE02. Device ID ổn định, IP không dùng làm khóa; MAC/chip ID là metadata phần cứng hoặc mapping provisioning, không phải credential. Room ID và tên hiển thị do cấu hình registry của gateway quản lý, không tự đổi vì info mới.
- Trên mỗi node: sensor/input/actuator driver → control & sampling service → transport adapter (MQTT direct hoặc child link). Parent có thêm bridge adapter riêng, không chặn task điều khiển board của chính nó. Điều khiển vật lý không đi vòng qua cloud/gateway. MCU xác nhận trạng thái đã áp dụng; GPIO/ACK không chứng minh tải thật hoạt động nếu không có feedback độc lập.
- Giữ mock backend và adapter để regression; không tự fallback từ real sang mock. Firmware .bin prototype S3 không dùng cho ESP32 classic. GitHub HTTPS OTA cho direct node chỉ khi target/partition/network phù hợp; child cần phương án riêng (R7).

### 3.2 Phân cấp quản lý và nguyên tắc mở rộng

`Home → Room/Zone → Node (ESP32 + board) → Channel (switch/sensor/energy)`.

- Một Node có 0..N switch và 0..N sensor channel. Một module DHT11 có thể sinh hai channel nhiệt độ/độ ẩm; phân biệt số module vật lý và số đại lượng đo. Khóa channel là `(device_id, channel_id)`, không phải channel_id toàn cục. Không mặc định 1 node = 1 phòng nếu nhóm chưa xác nhận.
- Gateway registry lưu identity, metadata phòng, hardware/firmware version, schema version, capability, topology/parent, connection freshness, state và measurement quality. Dùng một pipeline xử lý wildcard và registry chung thay vì flow cố định cho từng board. Không mở rộng thành platform provisioning/mesh tổng quát khi chưa cần.
- Chỉ onboard 4 node đã đăng ký/allowlist; capability discovery không phải tự cấp quyền cho thiết bị lạ. Dashboard sinh hoặc lọc thành phần dựa trên capability đã validate; widget ThingsBoard dùng entity aliases/keys phù hợp khả năng tenant, không cam kết tự sinh widget tùy ý nếu chưa thử.

## 4. Quy tắc thực thi cho Agent

1. Đọc roadmap này, `AGENTS.md` nếu có, `docs/REAL_SYSTEM_ROADMAP_HANDOFF.md`, rồi `docs/PROGRESS.md`, `docs/MQTT_PROTOCOL.md`, `docs/TEST_PLAN.md`. File nào không tồn tại ghi MISSING; không bịa nội dung. Roadmap prototype chỉ là tham chiếu, contract trong repo và quyết định được nhóm duyệt có ưu tiên cao hơn.
2. Kiểm tra git status, nhánh, layout và phiên bản thật; bảo toàn thay đổi người dùng. Không reset, xóa config/tenant/device hoặc flash thiết bị ngoài phạm vi được phép. Backup flow/config trước khi sửa; không ghi secrets vào log/commit.
3. Làm từng bước nhỏ theo dependency. Mỗi bước: mục tiêu → đầu vào → file thay đổi → thực hiện → phép test → kết quả/evidence → cập nhật tiến độ. Nếu phần cứng chưa biết, làm phần mock/contract/test không phụ thuộc nó, ghi BLOCKED cho phần còn lại.
4. Phân biệt `MOCK` (giả lập), `BENCH` (phần cứng với điều kiện điện áp thấp đã duyệt), `REAL_LOAD` (tải thực đã duyệt). Trạng thái test: NOT_RUN/PASS/FAIL/BLOCKED; SKIPPED phải có lý do và không tính PASS.
5. Không tự thao tác điện lưới, bỏ qua bảo vệ, vô hiệu hóa kiểm tra TLS hoặc tự bật tải khi reset. Mọi thao tác nguy hiểm cần thiết kế/quy trình được REVIEWER duyệt; agent chỉ lập checklist và ghi evidence. Nếu có nóng bất thường, mùi khét, quá dòng, điện áp sai, mất cách ly hoặc tải bật ngoài dự kiến: dừng, cách ly nguồn an toàn theo quy trình đã duyệt, báo EMB.
6. Không chạy OTA, flash, thay đổi router, cloud tenant hay cấu hình production khi chưa xác nhận đúng target, có backup/recovery và quyền. Không yêu cầu người dùng gửi password/token vào chat hoặc repo.
7. Không reread toàn repo mỗi phiên: đọc progress và tài liệu liên quan bước hiện tại; chỉ mở thêm file khi cần. Cập nhật index đường dẫn, lệnh build/test, quyết định và blockers sau mỗi bước.

## 5. Phase R0 — Khảo sát, freeze baseline và chốt phạm vi

**Owner:** TEAM; agent hỗ trợ. **Dependency:** không. **Deliverables:** baseline record, inventory, architecture, ownership, acceptance targets.

| Step | Thực hiện | Tiêu chí PASS / evidence |
|---|---|---|
| R0.1 | Kiểm tra repo IoT, repo nhúng nếu được cung cấp, actual contract, export config không chứa secrets, commit/tag baseline | Có revision, build command, flow export/backup, map file; ghi rõ tài liệu thiếu |
| R0.2 | Thu thập BOM, datasheet, sơ đồ 4 node (3 direct/1 child), parent và link, node/location, sensor, tải, công tắc, driver, nguồn, pin map | Mỗi node dự kiến có Node Sheet; unknown được đánh BLOCKED, không có giá trị tự suy đoán |
| R0.3 | Chốt network: AP/SSID/band tương thích từng MCU, LAN reachability, IP gateway, quyền thay đổi router/hotspot | Xác nhận AP 2.4 GHz/LAN reachability cho 3 direct node; parent-child link cùng kênh nếu ESP-NOW; ghi kết quả từng board test, chưa có board thì BLOCKED hardware |
| R0.4 | Chốt demo, owner từng bước và tiêu chí định lượng trong bảng Acceptance Targets | TEAM duyệt phạm vi, tải được phép demo, target đo, hành vi khi lỗi; có chữ ký/xác nhận ghi lại |
| R0.5 | Chạy lại regression prototype không phá cấu hình hiện có | Telemetry, local command, cloud RPC, ACK, online/offline được kiểm tra; log gắn commit; sai khác baseline được ghi FAIL/BLOCKED |

### 5.1 Register thông tin còn thiếu

| Hạng mục | Người xác nhận | Trạng thái |
|---|---|---|
| Số node/phòng, sơ đồ triển khai, vị trí gateway | TEAM | 4 node, 3 direct + 1 child đã biết; phòng/vị trí/parent thật UNKNOWN |
| Parent ID, child MAC/interface, giao thức liên node, kênh vô tuyến | EMB + IOT | ESP-NOW đề xuất; lựa chọn thực UNKNOWN |
| Số channel switch/sensor trên từng board và mapping UI | EMB + IOT | Board khác cấu hình đã biết; inventory từng board UNKNOWN |
| Điện năng: đo board/sensor hay tải, phương pháp, hardware meter, định mức | EMB + TEAM | UNKNOWN; không suy ra từ DHT11/LDR |
| Model/qty sensor, dải đo, độ chính xác, sampling | EMB + TEAM | UNKNOWN |
| Loại công tắc và tải, AC/DC, V/A/W, on/off/dimming | EMB + REVIEWER | UNKNOWN |
| Driver đóng cắt, mức kích, cách ly, định mức | EMB + REVIEWER | UNKNOWN |
| Board MCU cuối, flash/PSRAM, pin map, boot/strapping, bus | EMB | Giả định 4 ESP32 DevKit V1 thường; module/revision/flash và pin map UNKNOWN |
| Nguồn, regulator, bảo vệ, cách ly, nối đất nếu cần | EMB + REVIEWER | UNKNOWN |
| Feedback tải và mức xác nhận được yêu cầu | TEAM + EMB | UNKNOWN |
| Repo/branch/framework/build/owner firmware tầng dưới | EMB | UNKNOWN |
| AP/band, vùng phủ, LAN, hotspot/failover | IOT + TEAM | Chỉ có thông tin Wi-Fi nhà 5 GHz; còn lại UNKNOWN |
| Kịch bản demo và target đo | TEAM | UNKNOWN |
| Contract hiện hành, quyền tenant, device mapping | IOT | Có baseline báo cáo; cần đối chiếu thực tế |

### 5.2 Node Sheet — sao chép cho mỗi node vật lý

```yaml
node_id: TBD
room_id: TBD
location: TBD
transport_role: TBD # direct | parent | child
parent_node_id: TBD # chỉ child
peer_mac_and_channel: TBD # không chứa key
capability_revision: TBD
energy_channels: [] # scope, source, measurement method or rated power, unit
function: TBD
mcu_board_revision: TBD
firmware_repo_branch_framework: TBD
owner: TBD
power_source_voltage_current: TBD
schematic_pinmap_datasheets: TBD
sensors: [] # model, channel_id, bus/pin, range, unit, accuracy, sample interval
physical_inputs: [] # type, pin, active level, debounce/behavior
actuators: [] # channel, driver, load, ratings, isolation, default/safe state
feedback: TBD # independent measurement or no independent feedback
boot_reset_power_loss_policy: TBD
wifi_broker_cloud_loss_policy: TBD
sensor_actuator_fault_policy: TBD
network_and_ota_compatibility: TBD
demo_and_acceptance: TBD
status: UNKNOWN
```

Không coi `TBD` là giá trị cấu hình có thể build/flash cho hardware thật.

### 5.3 Acceptance Targets — điền trước test, không chỉnh ngưỡng sau khi xem kết quả

| Metric | Target | Cách đo |
|---|---|---|
| Sai số mỗi sensor | TBD theo datasheet và yêu cầu | So sánh reference phù hợp ở các điểm đã duyệt |
| Tần suất sample/publish, độ tuổi tối đa | TBD | Timestamp/sequence/log |
| Debounce và thời gian đáp ứng công tắc vật lý | TBD | Log hoặc đo phù hợp |
| Local/cloud command p95 và timeout | TBD | Gateway request→ACK; đo feedback vật lý riêng nếu có |
| Reconnect và phát hiện offline/stale | TBD | Log ngắt/khôi phục có kiểm soát |
| Số chu kỳ bật/tắt, reboot, fault injection | TBD | Test log từng chu kỳ, số lần lỗi |
| Soak duration, packet/sequence gap chấp nhận | TBD | Log từng node; tính loss theo session |
| Child command p95, heartbeat/timeout, link recovery, retry budget | TBD | So sánh direct/child, thử ngắt riêng link parent-child |
| Energy accuracy / coverage | TBD nếu có meter; estimate ghi phương pháp | Reference meter hoặc đối chiếu phép tính theo thời gian |
| Safety | Không có kích hoạt ngoài chính sách đã duyệt | Quan sát/đo trong điều kiện đã duyệt |

### 5.4 Phase R0-IOT — nhánh làm ngay, không chờ phần cứng

Sau R0.1 và thống nhất draft contract với EMB, IOT có thể triển khai nhánh này song song R1–R4 phần cứng. Chỉ mock/test sandbox, không chạy trên tải thật. Dùng fixture có 4 logical node, 3 MQTT client (một client publish/subscribe cho parent và child đúng ACL); cấu hình giả lập khác nhau, ít nhất một switch-only, một sensor-only và một mixed; board thứ tư tùy fixture. Tên phòng/số channel chỉ là dữ liệu test, không phải BOM.

| Step | Agent thực hiện | PASS / evidence |
|---|---|---|
| R0-I1 | Contract v1 audit + draft extension multi-channel, mapping parent/child, sample JSON và test fixtures | EMB/IOT duyệt schema trước khi freeze; regression single-channel cũ PASS |
| R0-I2 | Registry 4 nodes, 3 clients, mock forwarder có fault injection riêng parent/child | 4 danh tính độc lập, đúng ACL; không phát trạng thái child khi chỉ có heartbeat parent |
| R0-I3 | Node-RED multi-channel parser, routing, ACK, timeout, UI local | Đúng node/channel, unknown/stale đúng, không hard-code số công tắc |
| R0-I4 | ThingsBoard tenant hiện có: 4 entity test riêng hoặc sandbox được duyệt, telemetry/RPC/attributes | Child nhận RPC qua parent; đúng response và entity; không đụng entity nhóm khác |
| R0-I5 | Overview/Room/Node, counts, energy fixture, topology, schedule/scene regression | Số liệu khớp fixture, sensor-only không có switch UI, parent mất không ảnh hưởng 2 direct node khác |

**G0-IOT:** fixture và regression PASS trước cutover thực. Không đánh dấu R5/R6 hoặc hardware tests PASS bằng evidence mock. Nếu chỉ có ESP32-S3 prototype, dùng nó hoặc software endpoint để kiểm thử từng phần, không tuyên bố đã chạy 4 ESP32 DevKit V1 vật lý.

## 6. Phase R1 — Rà soát an toàn và chuẩn bị bench [HARDWARE GATE]

**Owner:** EMB + REVIEWER. **Dependency:** Node Sheet tương ứng hoàn chỉnh đủ để kiểm tra.

- R1.1: Kiểm tra datasheet, điện áp cấp, logic level, GPIO/bus/pull-up/boot pins, dòng và công suất nguồn, tương thích driver/tải, bảo vệ và cách ly. Output: schematic/pin map đã review; mọi mismatch được sửa hoặc BLOCKED.
- R1.2: Chốt bảng trạng thái khi boot/reset, mất nguồn, mất Wi-Fi/broker/gateway/cloud, sensor lỗi, lệnh trùng/cũ và OTA. Default-off là ứng viên cho tải phù hợp, không phải quy tắc áp dụng mù cho mọi tải. Output: safety policy theo từng kênh, TEAM duyệt.
- R1.3: Kiểm tra không tải và logic/bench điện áp thấp phù hợp; xác minh điện áp và dòng trong giới hạn đã duyệt, không có kích hoạt ngoài chính sách trong các chu kỳ khởi động/reset đã định. Output: log đo, ảnh setup và kết quả PASS/FAIL.
- **Gate G1:** tất cả mục liên quan đã PASS trước khi kết nối thiết bị theo cấu hình bench tương ứng; tải nguy hiểm vẫn BLOCKED đến gate G8. Không có schematic được duyệt thì không hướng dẫn đấu nối cụ thể.

## 7. Phase R2 — Sensor pipeline, từng sensor/channel độc lập

**Owner:** EMB (driver), IOT (schema). **Dependency:** G1 cho sensor tương ứng.

Lặp R2.1–R2.5 cho từng sensor/channel; không gộp nhiều sensor chưa chạy vào một lần debug.

| Step | Thực hiện | PASS / evidence |
|---|---|---|
| R2.1 | Driver tối thiểu, đọc serial, đúng unit/range/interval | Đọc được dữ liệu thật, trace có timestamp; không lấy random thay sensor |
| R2.2 | So sánh reference và hiệu chuẩn/lọc nếu cần | Sai số đáp ứng target được duyệt, lưu cặp số đo và phương pháp |
| R2.3 | Test lỗi sensor an toàn: disconnect nếu phần cứng cho phép, invalid/out-of-range | Phát hiện lỗi, không biến lỗi thành giá trị bình thường, phục hồi đúng policy |
| R2.4 | Tạo interface sample/value/unit/quality và mapping telemetry | Unit, valid/invalid, timestamp/seq được thống nhất; contract test PASS |
| R2.5 | Ghép sensor đã PASS vào node; kiểm tra đồng thời nếu node nhiều sensor | Không xung đột GPIO/bus, chu kỳ sampling đạt target, không block điều khiển |

**G2:** từng sensor thực có serial evidence và kết quả đo trước khi được đưa lên dashboard dưới dạng số đo thật.

## 8. Phase R3 — Công tắc và actuator thật trên bench [HARDWARE GATE]

**Owner:** EMB; IOT hỗ trợ ACK/state. **Dependency:** G1 cho kênh tương ứng. R2 và R3 có thể làm song song nếu setup an toàn và độc lập.

| Step | Thực hiện | PASS / evidence |
|---|---|---|
| R3.1 | Input driver, xác minh kiểu công tắc/mức kích/debounce theo loại đã chốt | Mỗi thao tác hợp lệ tạo đúng sự kiện; không double-trigger ngoài target; log đo |
| R3.2 | Kiểm tra actuator output bằng logic/LED hoặc tải điện áp thấp đã duyệt | Đúng trạng thái đích và polarity; không tự kích hoạt ngoài policy |
| R3.3 | Kết hợp input vật lý và control service duy nhất | Công tắc hoạt động không cần gateway; ghi nhận trạng thái áp dụng sau thao tác |
| R3.4 | Kiểm tra reboot/reset/mất kết nối, reconnect, lệnh lặp và lỗi | Đúng policy, không thực thi lệnh quá hạn, không kích ngoài dự kiến |
| R3.5 | Nếu có feedback độc lập: phân biệt requested/applied/measured và mismatch | Feedback khớp reference theo target; nếu không có, ghi feedback unavailable |

**G3:** từng kênh PASS bench trước tích hợp điều khiển từ xa. Chưa phải nghiệm thu tải thực hoặc tuổi thọ relay.

## 9. Phase R4 — Chuẩn hóa firmware node

**Owner:** EMB + IOT. **Dependency:** R0 contract review; G2/G3 tương ứng trước bật real backend.

- R4.1: Inspect firmware thực, tận dụng driver đã có. Không ép Arduino/PlatformIO hay sao chép pin map prototype. Tách interface sensor, input, actuator, control service, MQTT/transport, OTA, board config. Giữ mock và real backend tách biệt; profile thực không tự fallback sang random data.
- R4.2: Control service xử lý tuần tự lệnh vật lý, local/cloud; set trạng thái đích idempotent; không dùng toggle qua MQTT. Trả kết quả sau apply/fault, hỗ trợ timeout/mismatch. Trạng thái an toàn ưu tiên hơn remote command.
- R4.3: Device ID ổn định, Client ID duy nhất, schema, heartbeat/LWT, reconnect có backoff, watchdog nếu phù hợp; logic vật lý không bị chặn bởi Wi-Fi/OTA.
- R4.4: Build theo đúng board/profile, kiểm tra footprint/partition và cổng nạp; regression mock + unit test driver adapter/control service. Flash bench chỉ sau xác nhận target và recovery.
- **PASS/G4:** build có thể tái lập, mock regression không hỏng, real profile chỉ dùng driver thật đã duyệt; log serial thể hiện version/profile/device ID không có credentials; test input vật lý khi mất mạng vẫn đúng policy.

## 10. Phase R5 — Tích hợp MQTT multi-channel, direct/child và gateway

**Owner:** IOT + EMB. **Dependency:** R0.1, G4; chỉ dùng sensor/kênh đã PASS bench.

### 10.1 Contract: giữ v1, thay đổi có kiểm soát

Bảng dưới lấy từ roadmap prototype; agent phải đối chiếu với `docs/MQTT_PROTOCOL.md` và code hiện hành. QoS là mục tiêu thiết kế, không phải số đo đã xác minh.

| Topic `home/{device_id}/...` | Hướng | QoS mục tiêu | Retain |
|---|---|---|---|
| telemetry | ESP→GW | 0 | No |
| state/status/info | ESP→GW | 1 | Yes |
| cmd | GW→ESP | 1 | No |
| ack | ESP→GW | 1 | No |
| ota/cmd | GW→ESP | 1 | No |
| ota/status | ESP→GW | 1 kết quả, 0 progress nếu phù hợp | No |

- Giữ action `set_switch`, boolean trạng thái đích, `request_id`, ACK timeout, validation và ACL hiện hành. Không retain command/OTA command; xử lý duplicate idempotent, không phát lại lệnh cũ sau reconnect. Retained state có thể stale; UI cần status/last_seen.
- Telemetry thực chỉ chứa trường được đo/tính hợp lệ theo thiết kế đã duyệt. Giữ `simulated` phù hợp với schema hiện hành; không đổi thành false trên generator mock. Tách nguồn/quality nếu node có dữ liệu hỗn hợp. Trường sensor lỗi không được thay bằng số random/0 nếu 0 có ý nghĩa hợp lệ.
- Giữ seq theo session và phân biệt reboot; timestamp đo nếu có đồng hồ đáng tin, nếu chưa có thì gateway lưu receive timestamp và ghi rõ loại thời gian. Không dùng uptime làm epoch.
- Bắt buộc hỗ trợ multi-channel cho mô hình 4 board; giữ compatibility single-channel v1. Chốt `channel_id`, scope ACK/state, RPC mapping và compatibility trước khi code. Có thể dùng additive extension nếu parser cũ bỏ qua field mới an toàn; breaking change cần schema version mới, migration, rollback và regression. Không tự áp schema v2 khi chưa cần.
- `info` mô tả device_type/hardware_revision/firmware_version, sensor/channel inventory khi được thống nhất. Không gửi secrets.
- Khi chuyển SW01/SW02 demo sang node thật: chọn ID mới hoặc ngừng endpoint demo rồi migrate ID đã duyệt. Không cho mock và real publish cùng ID/Client ID. Kiểm tra retained state và lịch sử ThingsBoard trước cutover; không xóa dữ liệu tenant chung tùy ý.

Ví dụ contract v1 **minh họa từ roadmap cũ, phải đối chiếu repo**:

```json
{"request_id":"cmd-001","action":"set_switch","value":true,"source":"local_dashboard"}
```

```json
{"request_id":"cmd-001","success":true,"switch_state":true}
```

ACK trên chỉ xác nhận trạng thái điều khiển đã áp dụng theo contract; không chứng minh tải đã hoạt động. Các trường feedback/quality mới là đề xuất cần duyệt, không mặc định parser hiện tại hiểu chúng.

### 10.2 Draft contract multi-channel và capability discovery (chưa freeze)

Bảo toàn tên field `action` trong v1, không đổi thành `method` ở local MQTT chỉ vì ThingsBoard RPC dùng `method`. Agent đọc contract repo trước khi freeze. Ví dụ dưới là đề xuất; nếu không tương thích, tạo adapter/version mới và migration test. NODE02/NODE04 và channel dưới chỉ minh họa.

`home/NODE04/info` (publish boot/reconnect/capability change; retain nếu contract cho phép):

```json
{"device_id":"NODE04","schema_version":"1.1","capability_revision":1,"device_type":"mixed_board","hardware_revision":"TBD","firmware_version":"1.0.0","connection_type":"indirect","parent_id":"NODE02","capabilities":{"switches":[{"id":"SW01","name":"Switch 1"},{"id":"SW02","name":"Switch 2"}],"sensors":[{"id":"TEMP01","type":"temperature","unit":"°C"},{"id":"HUM01","type":"humidity","unit":"%RH"},{"id":"LDR01","type":"light","unit":"raw"}],"energy":[]}}
```

`home/NODE04/telemetry` (snapshot hoặc sample partial; định nghĩa rõ merge semantics, seq theo boot/session):

```json
{"boot_id":"boot-01","seq":42,"simulated":true,"sensors":{"TEMP01":{"value":28.5,"quality":"valid"},"HUM01":{"value":65.0,"quality":"valid"},"LDR01":{"value":null,"quality":"invalid"}}}
```

`home/NODE04/cmd`, `ack`, `state` lần lượt:

```json
{"request_id":"cmd-0042","action":"set_switch","channel_id":"SW02","value":true,"source":"local_dashboard"}
```
```json
{"request_id":"cmd-0042","channel_id":"SW02","success":true,"switch_state":true}
```
```json
{"boot_id":"boot-01","state_seq":7,"switches":{"SW01":false,"SW02":true},"request_id":"cmd-0042"}
```

- `state` là snapshot đầy đủ các switch ở ví dụ này; publish boot/reconnect và mọi thay đổi (kể cả công tắc vật lý). ACK là kết quả từng channel; lỗi có code được thống nhất. UI xác nhận từ ACK/state hợp lệ, đánh dấu pending/timeout/unknown, không thay confirmed state chỉ vì click. Không dùng ACK transport làm ACK thực thi. Reject channel không được khai báo, sai type hoặc missing channel khi node có nhiều switch; v1 thiếu channel chỉ map nếu endpoint legacy đúng 1 channel đã cấu hình. Không suy ra theo thứ tự array.
- Registry validate schema/version, ID, channel duy nhất theo node, unit, type, size, parent mapping và revision; unknown channel không tự tạo quyền điều khiển. Cấu hình capability thay đổi có quy trình duyệt; không xóa lịch sử. `room_id` và tên quản lý ở registry; firmware có thể gửi hint nhưng không ghi đè mapping đã duyệt.
- ThingsBoard: mỗi logical node là entity riêng; adapter flatten các đại lượng thành key ổn định theo channel (ví dụ `TEMP01_value`, `TEMP01_quality`, `SW02_state`), capability/topology là attributes, telemetry history riêng theo node. Dùng gateway connect/disconnect và RPC đúng tên entity đã map. RPC `method=set_switch`, `params={channel_id,value}` → local `action=set_switch`, giữ mapping RPC ID ↔ request_id ↔ node/channel, reply đúng entity và RPC ID sau ACK/timeout. Đối chiếu API và tenant thực trước code. Không gửi token từ ESP.
- QoS trong bảng là mục tiêu; verify thư viện có publish QoS cần thiết, không tuyên bố QoS 1 end-to-end nếu child link chỉ có MAC ACK. Command không retain, dedup và deadline có giới hạn; không replay lệnh cũ sau reconnect.

### 10.3 Parent–child transport [NETWORK GATE]

**Owner:** EMB implement link/firmware; IOT define routing, ACL, status, test; TEAM chốt protocol. Giới hạn một hop nội bộ. ESP-NOW nếu được chọn: Wi-Fi STA 2.4 GHz của parent và ESP-NOW peer phải dùng kênh tương thích; xác nhận AP/channel, kế hoạch xử lý đổi kênh/reconnect và MAC/interface đúng. Callback gửi thành công không đảm bảo ứng dụng nhận/thực thi; dùng ACK ứng dụng. Kiểm tra payload limit theo SDK/phiên bản thấp nhất đã xác nhận, không giả định JSON lớn vừa một frame. Chọn encoding nhỏ gọn hoặc cơ chế phân mảnh có giới hạn nếu thật cần; callback đưa vào queue, không block network/control task. Dùng unicast peer allowlist và mã hóa/xác thực phù hợp (khóa cấu hình cục bộ, không commit).

- Uplink: child tạo identity, payload, session/seq → parent validate peer-to-ID, forward nguyên logical ID vào `home/NODE04/...`. Parent không sửa nguồn, không phát telemetry giả khi child mất. Parent dùng MQTT Client ID của nó, không giả tạo MQTT connection thứ tư.
- Downlink: broker `home/NODE04/cmd` → parent subscribe đúng child → forward request_id, channel_id, action, value và deadline/budget → child validate/dedup/apply → ACK/state từ child → parent → broker → gateway. Dùng message type, source/destination, sequence/session, bounded queue/retry và timeout theo contract link. Không dùng toggle; retry giữ request_id và không chạy lệnh đã hết hạn. Parent ACK delivery riêng nếu cần, không synthesize `success=true` cho child.
- ACL: parent chỉ được publish/subscribe topic phù hợp cho chính nó và child được cấp quyền; direct node khác không được giả danh child/parent. Broker auth và ACL không tự xác thực peer ESP-NOW; parent kiểm tra mapping và peer authentication riêng. Gateway cũng kiểm tra inventory/route mapping. Không expose broker ra Internet.
- Online model: phân biệt parent MQTT reachability, child link reachability và data freshness từng channel. Parent dùng LWT của chính nó; child không có MQTT LWT độc lập. Parent phát child status theo heartbeat timeout; gateway đánh child unreachable ngay khi parent offline (kể cả retained child online); khi parent hồi phục, child chỉ online sau heartbeat/handshake mới. Nếu parent offline nhưng child còn liên lạc cục bộ, gateway chỉ biết unreachable, không khẳng định child mất nguồn. Dashboard lưu last_seen và stale data, disable remote command; physical control vẫn theo policy. Parent reboot/reconnect yêu cầu child republish info/state, không replay stale command.

| Step | Thực hiện | PASS / evidence |
|---|---|---|
| R5-L1 | Chốt link, peer mapping, message types, payload size, security, timeout/retry, channel policy | Tài liệu được EMB/IOT duyệt; kiểm tra 2.4 GHz và link bench trên 2 MCU thật |
| R5-L2 | Child → parent → MQTT (info/telemetry/state/heartbeat) | Device ID/seq/value giữ nguyên; 2 endpoint độc lập, không duplicate giả |
| R5-L3 | MQTT → parent → child và ACK/state quay lại | Local/cloud command đúng child/channel; parent board không đổi; timeout không giả success |
| R5-L4 | Mất riêng child link, mất parent, reconnect/reboot, wrong peer, duplicate/expired | Online/stale đúng từng node, 2 direct node khác hoạt động; physical behavior đúng policy |
| R5-L5 | Test concurrent parent control + forwarding, payload boundaries và soak ngắn | Không block driver/control task, đạt target đã duyệt; lưu latency/gap/retry theo node |

**G5-L:** PASS trên 2 MCU thật cho đường child trước khi cutover node 4; test mô phỏng R0-IOT không thay thế G5-L.

### 10.4 Các bước tích hợp

| Step | Thực hiện | PASS / evidence |
|---|---|---|
| R5.1 | Đăng ký một node thật và ACL phù hợp; verify broker reachability | ID không trùng, xác thực đúng, node không publish/subscribe trái quyền |
| R5.2 | Publish telemetry real, compare serial → broker → Node-RED | Payload, giá trị, đơn vị, nguồn khớp; invalid được biểu diễn đúng |
| R5.3 | Điều khiển local và nhận ACK/state, test thao tác vật lý | Request ID khớp; dashboard đổi theo state nhận; T20 bench được ghi riêng |
| R5.4 | ThingsBoard Gateway API mapping, telemetry/RPC từ tenant hiện có | Giá trị/state đồng nhất; cloud RPC nhận phản hồi tương ứng, timeout không giả success |
| R5.5 | Negative tests: invalid JSON, duplicate, stale state, offline, ID collision | Không kích tải ngoài policy; gateway hiển thị lỗi đúng; regression mock PASS |

**G5:** ít nhất một direct node thật đã chốt cấu hình truyền telemetry và/hoặc điều khiển qua toàn tuyến đúng capability; lặp cho 3 direct node. Child cần thêm G5-L. Nếu node chỉ đo thì không ép có switch/ACK.

## 11. Phase R6 — Quản lý 4 node, đa kênh, dashboard và năng lượng

**Owner:** IOT; EMB phối hợp. **Dependency:** G5 từng loại node muốn thêm.

- R6.1: Onboard từng node theo inventory, registry động, tên/phòng/đơn vị/capability. Test ID duy nhất, không cross-control, không lẫn telemetry mock và real.
- R6.2: Tái sử dụng Node-RED và ThingsBoard dashboard; thêm widget/capability theo node thực. Hiển thị measured/applied/unknown/stale đúng mức evidence. Test cập nhật local/cloud khi physical input thay đổi.
- R6.3: Chỉ bật lịch/scene đã duyệt, có kiểm tra thiết bị online, lỗi, timeout và safety policy. Không tự động kích tải nguy hiểm hoặc retry mù khi không biết kết quả trước đó.
- R6.4: Backup/export flow, dashboard/config được phép, log diff; không động đến thiết bị/dashboards ngoài nhóm trong tenant chung.
- ### 11.1 Dashboard theo capability (tái sử dụng giao diện cũ)

| Trang/nhóm UI | Nội dung tối thiểu |
|---|---|
| Overview | 4 node logical; 3 direct + 1 child; online/unreachable/unknown; tổng switch đã khai báo, ON/OFF/unknown; số sensor channel; năng lượng có coverage |
| Rooms | Lọc theo room, danh sách node và switch/sensor của phòng, điều khiển từng channel; room chưa map hiện Unassigned |
| Devices | Board identity, version, capability, state/quality/last_seen; sensor-only không hiện nút switch |
| Network | Parent/child topology, direct MQTT status, child heartbeat/link status, stale, retry/latency nếu có |
| Energy | W, Wh/kWh, scope và measured/estimated/unavailable, biểu đồ node/phòng/tổng nhà |
| OTA / System / Automation | Tái sử dụng trang cũ, target đúng node/channel; disable action không hỗ trợ hoặc offline; scene trả kết quả từng channel |

- R6.5: Counts lấy từ registry đã duyệt; tách switch offline/unknown khỏi OFF, phân biệt số module và số channel. Test thay đổi capability và mapping phòng, không hard-code 4 widget config giống nhau. Với ThingsBoard có thể dùng widget template/alias hoặc cấu hình view từ registry; tránh dựng lại tenant.
- R6.6: Thêm topology status, kiểm thử parent offline/child unreachable, riêng child mất link, state stale sau reconnect; không lấy trạng thái MQTT parent đại diện cho child.
- R6.7: Schedule/scene và all-off chỉ tác động channel đã khai báo và được phép; không báo thành công toàn nhóm nếu có timeout/offline. Test physical update đồng bộ UI cả hai tầng. Lưu error per channel.

### 11.2 Energy Management — chỉ triển khai theo nguồn dữ liệu được duyệt

Owner cần xác nhận muốn đo mức tiêu thụ của chính sensor/board hay tải do switch điều khiển (hoặc cả hai). DHT11 và LDR không tự cung cấp số đo điện năng. Công tắc ON không phải bằng chứng công suất thật. Không lựa chọn meter hoặc hướng dẫn đấu điện lưới khi chưa có schematic/approval.

| Mode | Dữ liệu và yêu cầu |
|---|---|
| measured | Meter đã duyệt, scope (sensor/board/load), công suất W và/hoặc bộ đếm Wh, timestamp/quality; kiểm chứng với reference; xử lý reset/wrap/gap |
| estimated | Công suất định mức được owner xác nhận, thời gian hoạt động thật hoặc duty cycle có căn cứ; E_Wh = P_W × t_h; gắn nhãn ước tính, không dùng random power của prototype |
| unavailable | Không có meter hay định mức/thời gian đáng tin; hiển thị N/A, không gán 0 |

- R6-E1: Chốt danh sách energy channel, scope, unit, nguồn, target accuracy/coverage. Nếu chưa có phần cứng, làm fixture và UI N/A/estimated có nguồn được duyệt; đo thật BLOCKED.
- R6-E2: Chốt schema additive: mỗi energy channel có `scope`, `mode`, `power_w` (nullable), `energy_wh` (nullable), `quality`, timestamp/session hoặc counter metadata. Tích phân công suất theo interval hợp lệ (Wh = tổng P × Δt_seconds / 3600) hoặc dùng delta bộ đếm; không cộng lại toàn bộ cumulative counter mỗi sample. Không ngoại suy khoảng mất dữ liệu hoặc tự coi tải mất mạng là OFF; đánh dấu coverage/gap. Ước tính sensor/board luôn bật cần uptime/duty profile và rated power đã xác nhận, không dùng switch duration không liên quan.
- R6-E3: Tổng hợp theo node/phòng/toàn nhà trên cùng time window; không cộng meter tổng board với các submeter cùng phạm vi, tránh double counting; không trộn measured và estimated thành số đo thật. Hiện số lượng channel có dữ liệu, khoảng thiếu, và tách subtotal theo mode. Test reset/counter wrap, missing sample, timezone/period và known-value fixture.
- R6-E4: Nếu meter thật thuộc scope, EMB/REVIEWER duyệt setup rồi test reference trên bench/tải được phép; IOT compare serial/broker/cloud/UI. Nếu không, báo rõ demo chỉ estimated hoặc unavailable.

**G6:** 4 logical node trong phạm vi demo được xác định đúng, 3 direct + 1 child đã qua G5/G5-L, lệnh chỉ ảnh hưởng đúng node/kênh, số lượng UI khớp registry, energy có nguồn/quality, các regression trước vẫn PASS. Không tuyên bố trạng thái tải vật lý khi không có feedback. Nếu thiếu board thật chỉ ghi MOCK/BLOCKED tương ứng.

## 12. Phase R7 — Reliability, offline và OTA [HARDWARE/NETWORK GATES]

**Owner:** TEAM. **Dependency:** G5 cho node thử; G6 cho soak nhiều node. Chạy bench trước tải thật.

- R7.1: Chạy ma trận lỗi mục 14 trên node thật với setup bench đã duyệt. Thử T20/T21; ghi rõ network nào bị ngắt và trạng thái local/cloud.
- R7.2: Mất WAN router thực chỉ khi được quyền và có phương án khôi phục; xác nhận LAN còn hoạt động và WAN thật sự mất. Cloud adapter mô phỏng offline là test khác. Hotspot 4G failover chỉ triển khai nếu phạm vi demo yêu cầu và AP/band/LAN reachability đã xác nhận; không ghi PASS nếu chưa thử.
- R7.3: OTA direct node chỉ cho board/build/partition tương thích (ESP32 classic khác ESP32-S3; xác nhận flash/partition từng board); kiểm tra manifest/version/hardware target, URL HTTPS xác minh chứng chỉ, integrity, xác thực firmware theo thiết kế; không dùng chung .bin giữa board không tương thích. Giữ check/install tách biệt, không tự update mọi node. Test trên bench, đưa actuator về policy đã duyệt, backup/recovery sẵn sàng.
- R7.4: Kiểm tra cập nhật hợp lệ, sai target, file lỗi/gián đoạn, reboot, rollback; T16 reset PENDING_VERIFY và nhánh verifyOta()==false phải lưu evidence riêng. Nhánh chưa giải quyết là FAIL/BLOCKED theo kết quả, không gộp PASS. Không đưa OTA lên tải thật khi chưa có recovery/policy phù hợp.
- R7.4b: OTA child là extension ưu tiên thấp, không mặc định hỗ trợ HTTPS trực tiếp. Chọn có điều kiện: (A) maintenance mode tạm kết nối Wi-Fi 2.4 GHz có Internet nếu policy/phạm vi cho phép, verify route và quay về child mode; (B) parent tải firmware đúng target rồi truyền từng chunk có sequence, integrity, retry/timeout và giới hạn tài nguyên, child tự xác thực artifact/ghi OTA partition, báo tiến trình và rollback; (C) cập nhật qua USB/manual nếu chưa đủ thời gian. Không coi parent download xong là child update xong. Phương án B cần thiết kế/test riêng, không block core 4-node demo. UI capability phân biệt supported/deferred/manual; không gửi lệnh install nếu chưa hỗ trợ. Mọi OTA thử bench trước.
- R7.5: Soak nhiều node, đo command latency local/cloud, sample gaps, reconnect, stale detection, trạng thái vật lý nếu feedback có. Dùng target đã duyệt; ghi N, p50/p95/max, số timeout/gap/error; không lấy soak mock 1 giờ làm kết quả thực.
- **G7:** các test bắt buộc đã PASS trong phạm vi bench; test hoãn có lý do và ảnh hưởng demo được TEAM chấp nhận; không chấp nhận bỏ qua lỗi safety.

## 13. Phase R8 — Nghiệm thu mô hình thực [REAL LOAD GATE]

**Owner:** EMB + REVIEWER + IOT. **Dependency:** G1–G7 tương ứng chức năng/tải demo.

- R8.1: REVIEWER duyệt sơ đồ, định mức, bảo vệ/cách ly, quy trình cấp/ngắt nguồn và dừng khẩn, setup/che chắn của tải nguy hiểm nếu có. Nếu không đủ điều kiện thì chỉ demo bench điện áp thấp đã duyệt và ghi rõ giới hạn.
- R8.2: Chạy từng tải đã duyệt theo quy trình chuyên môn; xác nhận trạng thái vật lý bằng phương pháp đã duyệt, đo điều kiện hoạt động cần thiết, kiểm tra hành vi an toàn. Không tự thiết kế hướng dẫn nối điện lưới trong roadmap này.
- R8.3: Demo end-to-end theo thứ tự: sensor thật → serial/Node-RED/ThingsBoard; công tắc vật lý → trạng thái local/cloud; local command → thiết bị; remote RPC → thiết bị; mất gateway → điều khiển vật lý (nếu nằm trong yêu cầu); lỗi/khôi phục; OTA chỉ nếu đã PASS phạm vi đó.
- R8.4: Đóng gói revision, BOM/schematic, protocol, runbook gateway, recovery firmware, test evidence, ảnh/video được phép và known limitations. Không đưa secrets vào gói.
- **G8/DONE:** TEAM ký xác nhận phạm vi demo thực, toàn bộ tiêu chí bắt buộc PASS, không có lỗi safety chưa xử lý; phần chưa test ghi rõ. Nếu chỉ bench PASS thì ghi `BENCH DEMO`, không ghi `REAL_LOAD PASS`.

## 14. Ma trận kiểm thử bổ sung (ID R-xx, không ghi đè Txx cũ)

Tất cả test R-xx ban đầu NOT_RUN. Các target TBD được chốt ở R0.4. Khi một test lặp nhiều node/kênh, lưu kết quả riêng cho từng node/kênh.

| ID | Mode | Kịch bản | Tiêu chí PASS / evidence |
|---|---|---|---|
| R-01 | MOCK | Baseline regression | Telemetry, ACK, RPC, status đúng; log commit |
| R-02 | BENCH | Kiểm tra không tải và boot/reset | Thông số trong giới hạn; không kích ngoài policy |
| R-03 | BENCH | Sensor comparison | Sai số đạt target; reference/raw log |
| R-04 | BENCH | Sensor invalid/fault/recovery | Quality đúng, không giả số đo, recover theo policy |
| R-05 | BENCH | Input/debounce/output | Số thao tác/lần lỗi đạt target; trace |
| R-06 | BENCH | Physical switch → UI (T20) | State đúng ở MCU, local, cloud; ghi loại feedback |
| R-07 | BENCH | Gateway mất, physical switch (T21) | Điều khiển vật lý độc lập theo policy; log/quan sát |
| R-08 | BENCH | Telemetry end-to-end | Giá trị/unit/ID/quality khớp ở 3 tầng |
| R-09 | BENCH | Local command + ACK | Correct target, request_id, latency đạt target |
| R-10 | BENCH | ThingsBoard RPC | Correct target/response, latency đạt target |
| R-11 | BENCH | Concurrent physical/local/cloud | State cuối theo control policy, không cross-control |
| R-12 | BENCH | Invalid/duplicate/expired command | Không kích trái policy; error/timeout đúng |
| R-13 | BENCH | Wi-Fi loss/reconnect | Local control độc lập; online/stale/reconnect đúng |
| R-14 | BENCH | Broker/gateway restart | Không replay lệnh cũ; republish state, phục hồi |
| R-15 | MOCK/BENCH riêng | Cloud adapter down | LAN vẫn điều khiển; ghi rõ mode và cách inject |
| R-16 | BENCH | Mất WAN router thật | Có evidence WAN mất/LAN còn; LAN control hoạt động |
| R-17 | BENCH | Hotspot 4G failover (nếu scope) | Node tới broker/cloud qua mạng đã xác nhận; log route |
| R-18 | BENCH | Mất nguồn/reset có kiểm soát | Safe policy được giữ; không kích ngoài dự kiến |
| R-19 | BENCH | Multi-node/ACL | ID duy nhất, không lẫn dữ liệu/lệnh, ACL đúng |
| R-20 | BENCH | OTA valid/wrong target/corrupt/interrupted | Chỉ update đúng artifact; recovery theo policy |
| R-21a | BENCH | OTA reset PENDING_VERIFY | Bootloader rollback có log; test riêng với R-21b |
| R-21b | BENCH | verifyOta()==false first boot | Evidence rollback mong muốn; chưa giải quyết nếu FAIL |
| R-22 | BENCH | Soak và latency | Đạt target đã duyệt, log sample gap và request latency |
| R-23 | REAL_LOAD | Tải thực đã duyệt | REVIEWER xác nhận điều kiện; tải đáp ứng theo phép đo |
| R-24 | REAL_LOAD | Demo E2E và hành vi lỗi được phép | Đúng kịch bản, feedback/policy và evidence đầy đủ |

Không cố ý tạo lỗi điện nguy hiểm hoặc ngắt dây đang mang điện để thực hiện test. Phép fault injection vật lý phải có phương pháp an toàn được duyệt. R-23/24 BLOCKED nếu chưa qua R8.1.

### 14.1 Kiểm thử thêm cho topology và multi-channel (tất cả NOT_RUN)

| ID | Mode | Kịch bản | PASS / evidence |
|---|---|---|---|
| R-25 | MOCK | 4 logical devices / 3 MQTT clients; fixture switch-only/sensor-only/mixed | Registry/ThingsBoard 4 entity; số channel khớp fixture, không tạo client thứ 4 |
| R-26 | MOCK/BENCH riêng | Multi-channel command, legacy v1, wrong/missing channel | Chỉ đúng node/channel thay đổi; legacy tương thích; invalid bị reject |
| R-27 | BENCH | Child telemetry/state qua parent | ID/session/seq/quality khớp; không trộn parent và child |
| R-28 | BENCH | Local và cloud RPC tới child | ACK thực thi đúng child/channel/request_id, parent state không đổi; đo latency |
| R-29 | MOCK/BENCH riêng | Mất riêng child link | Parent online, child unreachable/stale, không giả success; direct node khác vẫn chạy |
| R-30 | MOCK/BENCH riêng | Parent mất MQTT/reboot | Child unreachable tại gateway dù retained online; chỉ online sau handshake mới; 2 direct còn lại không bị ảnh hưởng |
| R-31 | BENCH | Peer sai, packet duplicate/expired, reconnect/channel change | Reject peer không hợp lệ; không replay; link recover đúng policy hoặc báo lỗi rõ |
| R-32 | BENCH | Parent xử lý board riêng + child đồng thời | Đạt latency/queue/gap target, không block control; thử 4 board trước soak chính |
| R-33 | MOCK/BENCH riêng | Capability revision, malformed info, unknown node/channel, ACL | Không tự cấp quyền; counts đúng; không hard-code; ACL từ chối giả danh |
| R-34 | MOCK/BENCH riêng | Room/overview, stale/unknown, scene partial failure | Tổng theo registry, unknown không tính OFF; báo riêng lỗi từng kênh |
| R-35 | MOCK | Energy fixture (known values, missing samples, counter reset, overlap) | Tính Wh đúng, không double count; N/A/estimated/measured và coverage phân biệt |
| R-36 | BENCH/REAL_LOAD riêng | Energy measured nếu có meter đã duyệt | So sánh reference theo target; nếu không có meter ghi BLOCKED hoặc ngoài scope đã duyệt |
| R-37 | BENCH | Direct OTA đúng ESP32 classic, sai target S3 | Validate artifact/partition, reject sai, recovery an toàn |
| R-38 | BENCH | Child OTA nếu chọn triển khai | Transfer/install/ACK/version/recovery riêng của child; nếu deferred ghi SKIPPED có lý do |
| R-39 | BENCH | Child physical switch khi mất parent/gateway | Điều khiển vật lý độc lập theo policy, đồng bộ lại snapshot khi khôi phục |
| R-40 | BENCH | 4-node soak với 3 direct + 1 child | Per-node seq/gap, timeout/latency direct vs child, stale/reconnect đúng target; evidence cả 4 board |

R-01–R-24 giữ nguyên ID và lịch sử, không ghi đè kết quả prototype Txx. Các test MOCK/BENCH phải lưu record tách mode, không lấy PASS mock thay PASS bench.

## 15. Tổ chức tài liệu và evidence (đề xuất, thích nghi repo hiện có)

```text
SMART_HOME_IOT_IMPLEMENTATION_PLAN.md       # roadmap prototype, giữ nguyên
REAL_SMART_HOME_IMPLEMENTATION_ROADMAP.md   # roadmap tích hợp mới
AGENTS.md                                  # nếu có, giữ quy tắc repo
 docs/
   REAL_SYSTEM_ROADMAP_HANDOFF.md
   PROGRESS.md                             # cập nhật hoặc link progress thực
   MQTT_PROTOCOL.md                        # source of truth sau khi duyệt
   TEST_PLAN.md                            # giữ lịch sử Txx, link R-xx
   real-system/
     INVENTORY.md                          # BOM, node sheets
     ARCHITECTURE.md                       # topology, repo/ownership
     DEVICE_REGISTRY.md                    # mapping node/room/channel/parent, schema ref
     LINK_CONTRACT.md                      # parent-child transport, timeout/ACL/identity
     ENERGY_POLICY.md                      # scope, source, quality, aggregation
     SAFETY_AND_FAULT_POLICY.md
     ACCEPTANCE_TARGETS.md
     INTEGRATION_DECISIONS.md
     TEST_MATRIX.md                        # R-xx và evidence links
     PROGRESS.md                           # chỉ dùng nếu tách progress rõ ràng
     RUNBOOK.md
 tests/evidence/real-system/               # log/ảnh đã loại secrets, hoặc link nơi lưu
```

Không bắt buộc tạo thư mục nếu repo đã có nơi tương đương. Giữ một nguồn tiến độ chính; tránh nhân bản schema giữa nhiều file. Nếu repo nhúng riêng, ghi revision/link và cách đồng bộ, không ép merge repository.

Mỗi evidence record: test ID, mode, ngày, owner, node/channel, board/firmware revision, topology/network, setup/load, target, phương pháp, kết quả đo, PASS/FAIL/BLOCKED, đường dẫn log/ảnh, giới hạn. Log không chứa credentials. Lưu kết quả thực, không sinh dữ liệu giả để điền bảng nghiệm thu.

Mẫu checkpoint:

```markdown
## R-phase / step
- Status: NOT_RUN | IN_PROGRESS | PASS | FAIL | BLOCKED
- Mode: MOCK | BENCH | REAL_LOAD | DOCS
- Owner:
- Confirmed inputs / source:
- Commit / files changed:
- Test command or physical test reference:
- Result / evidence:
- Open issue / safety gate:
- User action required:
- Next smallest step:
```

## 16. Thứ tự ưu tiên và phụ thuộc

```text
R0.1 + contract draft → R0-IOT (4 logical node mock) ──────────┐
R0 → R1 → R2 (sensor) / R3 (switch) → R4 → R5 direct ─────────┼→ R6 → R7 → R8
R0 topology → R4 link adapter → R5-L (parent + child bench) ─┘
```

R0-IOT có thể làm trước khi có BOM chi tiết, nhưng contract/transport phải thống nhất với EMB. Lặp vertical slice từng channel và direct node, sau đó kiểm thử parent-child trên 2 MCU trước khi đưa đủ 4 board vào hệ thống. R7 có thể bắt đầu với node đầu tiên, soak đủ 4 sau R6. R8 chỉ cho tải/sensor đủ điều kiện. Không chờ OTA child hay meter thật nếu chưa nằm trong phạm vi bắt buộc; UI phải thể hiện giới hạn.

**Thứ tự ưu tiên cho IOT ngay bây giờ:** (1) freeze baseline + audit v1, chốt multi-channel/identity/ACK với EMB; (2) mock 4 node qua 3 client và fault injection; (3) registry + local/cloud routing + dashboard room/node/channel; (4) parent-child bench cùng EMB; (5) thay mock bằng từng board thật và regression; (6) energy theo nguồn đã chốt, OTA direct và test toàn hệ thống; (7) OTA child nếu đủ điều kiện. Không dựng lại gateway/tenant đang chạy. Trước khi làm code thay đổi lớn, agent ghi quyết định và diff nhỏ nhất cần thiết.

## 17. Prompt khởi động agent

> Đọc REAL_SMART_HOME_IMPLEMENTATION_ROADMAP.md, REAL_SYSTEM_ROADMAP_HANDOFF.md và các file contract/progress/test có trong repo. Đây là roadmap tích hợp mô hình thực, không phải xây lại prototype. Bắt đầu R0.1: xác minh baseline, trạng thái repo, giao thức hiện hành, tạo danh sách dữ liệu còn thiếu và Node Sheet cho thành viên nhúng. Sau R0.1, ưu tiên nhánh R0-IOT: contract đa kênh tương thích v1, 4 logical nodes/3 MQTT clients (parent minh họa NODE02), registry, route mock, local/cloud RPC và dashboard theo room/node/channel. Chốt link với EMB trước triển khai hardware; ESP-NOW mới là đề xuất. Chỉ làm từng step, chủ động thực hiện code/config/test được phép, ghi evidence và tiến độ. Không tự chọn linh kiện, GPIO, tải, nguồn, framework cuối hoặc tuyên bố đã nghiệm thu hardware khi chưa có test. Giữ tenant ThingsBoard và gateway hiện có. Khi thiếu thông tin hardware, đánh BLOCKED phần phụ thuộc và tiếp tục phần IoT độc lập có thể làm an toàn. Báo rõ việc cần người dùng/EMB thực hiện và bước tiếp theo.

## 18. Giới hạn của bản roadmap

- Có hồ sơ bàn giao, roadmap prototype và yêu cầu topology mới do owner cung cấp; đã tham chiếu tài liệu kỹ thuật chính thức cho ESP-NOW và ThingsBoard Gateway API. Chưa trực tiếp đọc `docs/MQTT_PROTOCOL.md`, `docs/PROGRESS.md`, `docs/TEST_PLAN.md` hoặc repo nhúng thật; agent cần đối chiếu trong R0.
- Không có thông số linh kiện/tải/schematic và tiêu chí demo; do đó không có BOM mua hàng, pin map, hướng dẫn đấu điện hay ngưỡng định lượng tự đặt. Bản này đủ để khởi động R0 và phần việc không phụ thuộc hardware, chưa đủ để cấp nguồn tải thực.
- Các phase R0–R8, phân vai, Node Sheet, test ID R-xx và cấu trúc tài liệu là đề xuất mới; TEAM xác nhận và điều chỉnh theo phần cứng thật. Không thay đổi trạng thái test đã báo cáo trong handoff.

- Chưa chốt parent thật, giao thức liên node, phân bổ sensor/switch/phòng, loại tải, cách đo năng lượng, flash/revision và policy OTA child. ID/JSON/fixture chỉ là thiết kế đề xuất; không coi như contract đã duyệt hay hardware đã chạy.

## 19. Changelog và tham chiếu kỹ thuật

- v0.1: Roadmap R0–R8 tích hợp phần cứng, safety gate, 25 test entries (R-01..R-24 với R-21a/b).
- v0.2: Cập nhật topology 3 direct + 1 child, capability registry, multi-channel, nhánh IOT mock độc lập, link test, dashboard phân cấp, energy và OTA theo transport; thêm R-25..R-40, giữ nguyên baseline và test cũ.
- Espressif ESP-NOW (ESP32): https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html — channel, peer, callback/ACK, payload và SDK; đối chiếu đúng SDK đang dùng.
- ThingsBoard MQTT Gateway API: https://thingsboard.io/docs/reference/gateway-mqtt-api/ — logical devices, telemetry, attributes, connect/disconnect và RPC; đối chiếu tenant/API hiện hành.
