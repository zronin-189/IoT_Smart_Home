# SMART HOME IoT — Kế hoạch triển khai dành cho AI Agent

> **Dự án:** Nhà thông minh — môn Hệ thống nhúng và IoT  
> **Phạm vi:** Từ ESP32 trở lên (firmware thử nghiệm, truyền thông, gateway, dashboard, cloud, OTA, kiểm thử và tích hợp).  
> **Phương pháp:** AI agent thực hiện phần lớn code, cấu hình và tài liệu; người dùng thao tác trên thiết bị thật, xác nhận kết quả và quyết định chuyển giai đoạn.  
> **Trạng thái ban đầu:** Kế hoạch chưa triển khai; không mặc định bất kỳ môi trường hay thiết bị nào đã được cấu hình.

---

## 1. Mục tiêu và phạm vi

Xây dựng nền tảng IoT nhà thông minh có khả năng giám sát, điều khiển nội bộ, điều khiển từ xa và quản lý firmware. Phát triển độc lập với hệ thống nhúng chính thức bằng cách dùng ESP32-S3 hiện có làm **Mock IoT Device**.

ESP32-S3 sinh dữ liệu ngẫu nhiên và mô phỏng công tắc bằng biến phần mềm. Sau khi nền tảng hoạt động, thay phần mô phỏng bằng dữ liệu và hàm điều khiển thực tế của firmware do thành viên còn lại phát triển. Không cần mua thêm cảm biến, relay hay thiết kế mạch trong giai đoạn nền tảng; không sử dụng camera chỉ vì board có camera.

### Kết quả cuối cùng

- [ ] ESP32 gửi telemetry về điện thoại qua Wi-Fi/MQTT.
- [ ] Điện thoại chạy Mosquitto, Node-RED và local dashboard.
- [ ] Node-RED chuyển dữ liệu lên ThingsBoard qua MQTT Gateway API.
- [ ] Điều khiển công tắc từ cả Node-RED lẫn ThingsBoard, có phản hồi từ ESP32.
- [ ] Quản lý nhiều thiết bị bằng Device ID, trạng thái kết nối, phiên bản firmware.
- [ ] Node-RED kích hoạt kiểm tra và cập nhật firmware từ GitHub; ESP32 tự tải qua HTTPS.
- [ ] Điều khiển nội bộ vẫn hoạt động khi mất Internet nhưng LAN còn hoạt động.
- [ ] Có quy trình cài đặt, cấu hình, khôi phục và bộ kiểm thử tái lập được.
- [ ] Tích hợp firmware thực tế mà không phải viết lại kiến trúc gateway/cloud.

### Chia phạm vi công việc

| Thành phần | Người phụ trách IoT + agent | Thành viên hệ thống nhúng |
|---|---|---|
| ESP32-S3 mock, Wi-Fi, MQTT, OTA thử nghiệm | Chính | Tham khảo |
| Mosquitto, Node-RED, dashboard, ThingsBoard, GitHub Release | Chính | — |
| Công tắc vật lý, GPIO, relay, mạch điện, xử lý nhúng | Không triển khai ở giai đoạn mock | Chính |
| Giao thức MQTT, ánh xạ dữ liệu, tích hợp, kiểm thử toàn hệ thống | Phối hợp | Phối hợp |

## 2. Chỉ dẫn bắt buộc cho AI agent

Đọc tài liệu này trước khi thao tác. Đây là roadmap và đặc tả kỹ thuật ban đầu, không phải yêu cầu thực hiện tất cả trong một lượt.

1. **Làm từng phase, từng bước nhỏ.** Bắt đầu Phase 0 hoặc phase chưa hoàn thành được chỉ định. Không tự triển khai phase sau khi phase hiện tại chưa được nghiệm thu.
2. Kiểm tra repository, `AGENTS.md` (nếu đã có), môi trường, phiên bản phần mềm và các tệp liên quan. Tôn trọng code hiện có; không reset/xóa/ghi đè tùy tiện. Chỉ đọc các tệp cần cho bước hiện tại.
3. Trước mỗi bước: nêu mục tiêu, tệp dự định thay đổi, yêu cầu người dùng thao tác (nếu có) và tiêu chí PASS. Sau đó tự thực hiện phần có thể làm bằng công cụ hiện có: viết code, tạo config, build, chạy test, phân tích log.
4. Không giả định agent có quyền truy cập điện thoại, cổng USB, router, ThingsBoard hay GitHub. Khi không truy cập được, cung cấp lệnh copy-paste, vị trí chạy lệnh, đường dẫn tệp, cách nhận kết quả đúng và cách lấy log lỗi. Người dùng chạy rồi gửi kết quả. Không tuyên bố đã cấu hình/flash/deploy nếu chưa có bằng chứng.
5. Không yêu cầu người dùng làm thủ công phần agent có thể thực hiện trực tiếp. Hạn chế hỏi lại thông tin đã có. Chỉ hỏi khi thông tin thực sự chặn bước hiện tại; các giả định có thể đảo ngược được phải ghi rõ.
6. Không công khai Wi-Fi password, MQTT credentials, ThingsBoard access token, GitHub token hay private key trong code, commit, tài liệu, log hoặc dashboard. Tạo file cấu hình mẫu và `.gitignore` trước khi dùng secrets. Không nhúng secrets dùng riêng vào firmware phát hành công khai.
7. Không tự mở cổng router ra Internet, cấp quyền root, xóa flash, thay partition trên thiết bị đang dùng, thực hiện OTA thật, push/release công khai hay thay đổi bảo mật có hậu quả nếu chưa được người dùng xác nhận.
8. Ưu tiên giải pháp đơn giản, ít dependency, dễ debug. Không tự thêm Docker/Kubernetes, backend riêng, microservice, ứng dụng mobile riêng, database hoặc hệ thống plugin phức tạp nếu chưa có nhu cầu.
9. Sau mỗi bước cập nhật `docs/PROGRESS.md`: trạng thái, tệp đã thay đổi, lệnh đã chạy, kết quả thực tế, blocker và bước kế tiếp. Sau mỗi phase cập nhật tài liệu liên quan và đề xuất checkpoint Git (không tự push).
10. Không dùng dữ liệu mô phỏng để thay cho kết quả kiểm thử thật. Đánh dấu rõ `NOT RUN`, `PASS`, `FAIL`, `BLOCKED`. Không tự chuyển phase nếu cần xác nhận từ thiết bị thật.

### Chu trình làm việc mỗi lượt

```text
Đọc roadmap + PROGRESS + tệp cần thiết
→ Xác định đúng một bước triển khai
→ Thực hiện / build / kiểm thử trong khả năng
→ Hướng dẫn thao tác thiết bị thật nếu cần
→ Thu kết quả và xử lý lỗi
→ Cập nhật PROGRESS
→ Nghiệm thu bước / phase rồi mới tiếp tục
```

Để tiết kiệm token, giữ `PROGRESS.md` ngắn gọn, tránh chép nguyên log; lưu log dài trong `tests/results/` (đã loại secrets). Không đọc lại toàn bộ repo mỗi lượt nếu đã có bản đồ cấu trúc và trạng thái mới nhất.

## 3. Kiến trúc hệ thống

```mermaid
flowchart BT
    subgraph LAN[Wi-Fi LAN tại nhà]
        ESP[ESP32-S3 mock / ESP32 công tắc thật]
        subgraph PHONE[Điện thoại Android - Termux]
            MQTT[Mosquitto MQTT Broker]
            NR[Node-RED Gateway Logic]
            UI[FlowFuse Local Dashboard]
            MQTT <--> NR
            NR <--> UI
        end
        ESP <-->|MQTT| MQTT
    end
    subgraph INTERNET[Internet]
        TB[ThingsBoard - Remote Dashboard]
        GH[GitHub - version.json và firmware.bin]
    end
    NR <-->|MQTT TLS - Gateway API và RPC| TB
    ESP <-->|HTTPS - OTA pull| GH
```

**Nguyên tắc:** ESP32 không kết nối trực tiếp đến ThingsBoard; Node-RED là gateway trung gian. MQTT broker local độc lập với ThingsBoard. Điện thoại được giữ tại nhà, dùng mạng Wi-Fi chung với ESP32 và có IP LAN ổn định (ưu tiên DHCP reservation trên router). Máy tính truy cập Node-RED Editor qua LAN để phát triển. ESP32 cần có đường ra Internet riêng qua Wi-Fi khi thực hiện OTA; điện thoại chỉ phát lệnh, không tải hoặc chuyển tiếp file `.bin` trong thiết kế này.

Node-RED và ThingsBoard không tự xác nhận công tắc đã đổi trạng thái khi mới gửi lệnh; chỉ cập nhật trạng thái xác nhận khi ESP32 phản hồi. Trạng thái relay trong firmware sau này không đồng nghĩa thiết bị điện thật đang hoạt động nếu không có cảm biến phản hồi vật lý.

## 4. Công nghệ và điều kiện cần xác minh

| Thành phần | Mặc định đề xuất |
|---|---|
| Board thử nghiệm | ESP32-S3 hiện có; xác minh model chính xác, flash/PSRAM, cổng USB |
| Toolchain mock | PlatformIO + Arduino framework; chọn board ID và thư viện sau khi kiểm tra board |
| Gateway | Điện thoại Android + Termux (không root) |
| Local broker | Eclipse Mosquitto, MQTT 3.1.1 hoặc phiên bản tương thích |
| Gateway logic | Node-RED |
| Local dashboard | `@flowfuse/node-red-dashboard` (Dashboard 2.0) |
| Cloud | ThingsBoard, MQTT Gateway API, server-side RPC |
| OTA | GitHub Releases + manifest JSON + app firmware binary, HTTPS |
| Debug | Serial Monitor, mosquitto_pub/sub, Node-RED Debug; MQTT Explorer tùy chọn |
| Version control | Git, GitHub; chưa giả định repo công khai hay riêng tư |
| Storage | Node-RED context cho MVP; lưu bền vững có chọn lọc khi cần |

Arduino là lựa chọn mặc định cho mock vì dễ phát triển nhanh; không bắt buộc firmware chính thức phải dùng Arduino. Nếu thư viện hoặc cấu hình Arduino không đáp ứng yêu cầu OTA/rollback, agent giải thích phương án thay thế (ví dụ ESP-IDF) trước khi đổi framework. Chọn thư viện MQTT theo khả năng QoS thật sự hỗ trợ; không giả định mọi thư viện Arduino hỗ trợ publish QoS 1.

### Thông số môi trường (điền trong Phase 0–1)

| Thông số | Giá trị ban đầu |
|---|---|
| Android version, model điện thoại | TBD |
| ESP32-S3 board ID, flash, USB port | TBD |
| SSID / password | Nhập cục bộ, không ghi vào roadmap |
| Gateway LAN IP | TBD |
| Local MQTT port | 1883 (LAN tin cậy có xác thực; TLS local nếu cần) |
| Node-RED port | 1880 (chỉ LAN) |
| ThingsBoard instance/edition, MQTT host/port | TBD, ưu tiên TLS |
| Device ID mock | `SW01` |
| Telemetry interval | 5000 ms |
| MQTT command timeout tại gateway | 5 giây (mặc định thử nghiệm, điều chỉnh theo kết quả đo) |
| GitHub repo/release URL | TBD |

## 5. Cấu trúc repository đề xuất

Nếu repo đã tồn tại, giữ cấu trúc phù hợp và chỉ điều chỉnh tối thiểu. Không tạo tất cả file rỗng chỉ để đủ cây thư mục.

```text
smart-home-iot/
├── SMART_HOME_IOT_IMPLEMENTATION_PLAN.md  # Tài liệu này
├── README.md                            # Cách chạy, cấu hình, tái lập
├── AGENTS.md                            # Chỉ dẫn ngắn, trỏ tới roadmap/progress
├── .gitignore
├── firmware/                            # Chỉ firmware mock ở giai đoạn đầu
│   ├── platformio.ini
│   ├── include/                         # Config mẫu, protocol
│   ├── src/                             # Wi-Fi/MQTT, mock, OTA khi cần
│   └── test/
├── gateway/
│   ├── flows.json                       # Export flow không chứa credentials
│   ├── mosquitto.conf.example
│   ├── settings.js.example
│   └── scripts/                         # Hướng dẫn/script setup và start/stop
├── thingsboard/
│   ├── dashboard.json                   # Export khi đã tạo
│   └── README.md                       # Gateway device, RPC, cách import
├── ota/
│   ├── version.example.json
│   └── README.md                       # Quy trình build, hash và release
├── docs/
│   ├── PROGRESS.md
│   ├── MQTT_PROTOCOL.md
│   └── TEST_PLAN.md
└── tests/
    ├── scripts/                         # MQTT mock/test nếu cần
    └── results/                         # Log đã loại secrets
```

`flows.json` phải đi kèm danh sách node/package và phiên bản đã dùng để có thể import lại. Không commit `flows_cred.json`, file secrets, token, dữ liệu môi trường hay firmware chứa credentials. Có thể đưa một file `.bin` an toàn lên GitHub Releases sau khi xác minh cách cấu hình Wi-Fi/MQTT độc lập với binary.

## 6. Communication Contract — giao thức chung v1

Đây là đề xuất ban đầu, cần thống nhất với thành viên nhúng trước khi tích hợp. Tách logic MQTT khỏi logic GPIO/relay. Node-RED xử lý theo `device_id`, không nhân bản một flow cho mỗi thiết bị.

### 6.1 MQTT topics local

Mẫu: `home/{device_id}/{type}`. Device ID ổn định, duy nhất, ví dụ `SW01`. Không dùng MQTT Client ID trùng giữa các thiết bị. Node-RED subscribe bằng wildcard như `home/+/telemetry`.

| Topic | Hướng | QoS mục tiêu | Retain |
|---|---|---:|---|
| `home/SW01/telemetry` | ESP → Gateway | 0 | Không |
| `home/SW01/state` | ESP → Gateway | 1 | Có |
| `home/SW01/status` | ESP → Gateway | 1 | Có |
| `home/SW01/info` | ESP → Gateway | 1 | Có |
| `home/SW01/cmd` | Gateway → ESP | 1 | Không |
| `home/SW01/ack` | ESP → Gateway | 1 | Không |
| `home/SW01/ota/cmd` | Gateway → ESP | 1 | Không |
| `home/SW01/ota/status` | ESP → Gateway | 1 cho kết quả, 0 tùy chọn cho progress | Không |

QoS thực tế phụ thuộc thư viện/publish/subscribe hai phía; kiểm chứng và ghi lại sai khác. QoS 1 có thể giao trùng, vì vậy lệnh phải idempotent. Không dùng lệnh `toggle` trong API từ xa; dùng `set_switch` với trạng thái đích rõ ràng. Không lưu retained command; dùng session không giữ lệnh cũ cho ESP trong MVP để tránh thực thi lệnh quá hạn sau reconnect. Nếu chọn session persistent về sau, bổ sung cơ chế expiry.

### 6.2 Payload mẫu

Telemetry (số ngẫu nhiên để thử đường truyền; RSSI và uptime lấy thực):

```json
{"schema_version":1,"seq":42,"temperature":28.5,"humidity":65.2,"power":12.5,"rssi":-52,"uptime_s":120,"simulated":true}
```

Thông tin thiết bị:

```json
{"schema_version":1,"device_type":"smart_switch","hardware_id":"esp32s3-test","firmware_version":"1.0.0","mock":true}
```

Trạng thái kết nối (publish `online` khi kết nối, LWT `offline`; publish offline chủ động nếu ngắt có kiểm soát):

```json
{"online":true}
```

Trạng thái công tắc xác nhận (publish khi boot, reconnect, thay đổi; `request_id` chỉ cần khi có lệnh tương ứng):

```json
{"switch_state":true,"request_id":"cmd-001","source":"local_dashboard"}
```

Lệnh điều khiển:

```json
{"request_id":"cmd-001","action":"set_switch","value":true,"source":"local_dashboard"}
```

Phản hồi lệnh (chỉ sau khi áp dụng hoặc phát hiện lỗi):

```json
{"request_id":"cmd-001","success":true,"switch_state":true}
```

Lệnh OTA (tách kiểm tra và cài đặt):

```json
{"request_id":"ota-check-001","action":"check"}
```

```json
{"request_id":"ota-install-001","action":"install","target_version":"1.1.0"}
```

Trạng thái OTA:

```json
{"request_id":"ota-check-001","status":"available","current_version":"1.0.0","latest_version":"1.1.0"}
```

### 6.3 Quy tắc xử lý

- Validate JSON, schema, action, kiểu dữ liệu, Device ID; bỏ qua payload không hợp lệ và ghi lỗi. Không dùng truthy/falsy thay cho kiểm tra boolean.
- `request_id` do gateway tạo duy nhất; map với ThingsBoard RPC ID. ESP xử lý lặp an toàn, cache ID gần đây ở mức phù hợp. Nếu ack mất, UI báo timeout/không xác định thay vì kết luận chắc chắn lệnh không được thực thi.
- Trong MVP chỉ cho một lệnh đang chờ trên mỗi thiết bị hoặc tuần tự hóa chúng. Hai dashboard có chung trạng thái từ ESP; xử lý lệnh cạnh tranh theo thứ tự ESP áp dụng, không theo dự đoán UI.
- Sau reconnect, ESP publish lại info/state/status; Node-RED khôi phục từ retained và dữ liệu mới. Retained online có thể cũ sau broker restart; kết hợp `last_seen`/heartbeat và trạng thái broker để đánh dấu stale/unknown. Khi gateway mất kết nối với broker, không hiển thị trạng thái cũ là live.
- Node-RED gắn thời điểm nhận telemetry (epoch milliseconds) nếu ESP chưa đồng bộ NTP; `seq` hỗ trợ debug, có thể reset khi reboot. Không dùng uptime làm timestamp Unix.
- Không đưa telemetry giả như power/nhiệt độ/độ ẩm vào báo cáo dưới dạng số đo thực; sau tích hợp chỉ publish các trường phần cứng thực sự có.

## 7. Roadmap triển khai

> Ưu tiên trước mắt: **Phase 0 → 1 → 2 → 3**. Sau khi hoàn thành Phase 3, đã có xương sống IoT. Các phase còn lại hoàn thiện sản phẩm, không làm song song khi đường truyền cơ bản chưa ổn định.

### Phase 0 — Bootstrap và khảo sát môi trường

**Mục tiêu:** Tạo nền làm việc cho agent, chọn đúng toolchain và xác định thiết bị thật.

- [ ] Kiểm tra repo và môi trường máy tính (Git, PlatformIO, USB/serial permissions, hệ điều hành).
- [ ] Xác định chính xác ESP32-S3 board, flash/PSRAM, cổng upload; không đoán board ID chỉ từ tên ESP32-S3.
- [ ] Xác định điện thoại Android, khả năng cài Termux và truy cập Wi-Fi LAN giữa các thiết bị.
- [ ] Tạo/điều chỉnh `.gitignore`, config mẫu, `README.md`, `docs/PROGRESS.md`, `docs/MQTT_PROTOCOL.md` và `AGENTS.md` ngắn nếu chưa có.
- [ ] Xác định instance ThingsBoard có thể truy cập, nhưng chưa cần tạo cloud integration.
- [ ] Build thử firmware tối thiểu, người dùng xác nhận trước khi flash; đọc Serial Monitor để kiểm tra board.

**Nghiệm thu:** Board chạy firmware test, serial hoạt động, cấu trúc repo và các thông số đã biết được ghi lại. Những thông tin chưa xác định phải được ghi `TBD`, không tự bịa.

### Phase 1 — Gateway Foundation (điện thoại)

**Mục tiêu:** Điện thoại chạy MQTT broker và Node-RED thật trong LAN.

1. [ ] Cài Termux từ nguồn chính thức/được hỗ trợ. Agent đối chiếu hướng dẫn Android của Node-RED và phiên bản Node.js tương thích trước khi đưa lệnh cài.
2. [ ] Cài Mosquitto, Node.js, Node-RED, FlowFuse Dashboard 2.0. Ghi phiên bản thực tế vào README.
3. [ ] Tạo Mosquitto config cho kết nối từ LAN, dùng tài khoản riêng cho ESP và gateway, xác thực và ACL phù hợp. Không bật anonymous làm cấu hình mặc định. Kiểm tra listener và đường dẫn config thực tế trong Termux.
4. [ ] Cấu hình Node-RED Editor/dashboard có xác thực phù hợp và chỉ truy cập từ mạng tin cậy. Không port-forward từ Internet.
5. [ ] Khởi động broker và Node-RED; tạo script start/stop/status đơn giản, tránh mở trùng process. Cấu hình khởi động cùng Android nếu khả thi, không phụ thuộc root.
6. [ ] Thử publish/subscribe trên điện thoại; từ máy tính kết nối broker và mở Node-RED Editor bằng IP điện thoại. Ví dụ: `http://<gateway-ip>:1880` (LAN thử nghiệm).
7. [ ] Tạo flow `MQTT In → JSON → Debug`; publish JSON thử từ máy tính và kiểm tra Node-RED nhận đúng.
8. [ ] Kiểm tra gateway khi tắt màn hình; hướng dẫn người dùng giới hạn battery optimization cho Termux nếu cần. Xác minh IP ổn định, Wi-Fi không bật client isolation, ghi lại cách restart.

**Nghiệm thu:** Máy tính gửi MQTT thành công vào broker điện thoại; Node-RED Debug hiển thị payload; Editor truy cập được trong LAN. Tắt màn hình tối thiểu 15 phút và kiểm tra dịch vụ còn chạy; nếu không, đánh dấu blocker trước khi phát triển tiếp.

**Lưu ý:** Có thể dùng broker/Node-RED trên máy tính tạm để cô lập lỗi, nhưng không đánh dấu Phase 1 PASS cho tới khi chạy được trên điện thoại thật.

### Phase 2 — Telemetry Pipeline (ESP → Node-RED → ThingsBoard)

**Mục tiêu:** Xây dựng luồng uplink hoàn chỉnh, dùng dữ liệu mock, chưa cần relay hoặc cảm biến.

#### 2A. Firmware mock và local

- [ ] Tạo firmware với kết nối Wi-Fi, MQTT, reconnect có backoff, serial log đã loại secrets; không dùng vòng lặp blocking dài làm gián đoạn MQTT.
- [ ] Mỗi 5 giây sinh temperature/humidity/power ngẫu nhiên trong phạm vi hợp lý; lấy RSSI/uptime thật; thêm `seq` và `simulated`.
- [ ] Publish `home/SW01/telemetry` dưới dạng JSON. Dùng config cục bộ cho broker IP, Wi-Fi và tài khoản.
- [ ] Node-RED parse topic để lấy Device ID, validate JSON, thêm timestamp, chuyển tới Debug và local dashboard tối giản (chart, gauge/text).
- [ ] Kiểm tra serial, MQTT subscriber và UI cùng nhận dữ liệu. Kiểm thử mất Wi-Fi ngắn rồi khôi phục.

#### 2B. Cloud adapter

- [ ] Người dùng đăng nhập ThingsBoard và tạo một Gateway Device theo edition đang sử dụng; lưu access token riêng, không gửi token vào tài liệu/chat/log.
- [ ] Agent cấu hình MQTT client thứ hai trong Node-RED kết nối ThingsBoard theo host/port/TLS phù hợp. Broker local và ThingsBoard là hai kết nối khác nhau.
- [ ] Node-RED dùng `v1/gateway/connect` để đăng ký child device `SW01`, sau đó chuyển telemetry tới `v1/gateway/telemetry`.
- [ ] Tạo dashboard ThingsBoard tối giản, gắn child device đúng alias; kiểm tra Latest Telemetry và biểu đồ.
- [ ] Tách flow theo chức năng: `Local MQTT Ingress`, `Device State`, `Local UI`, `ThingsBoard Adapter` (có thể là các tab/subflow). Không cần backend riêng.

Ví dụ mapping ThingsBoard (giá trị minh họa, không hardcode timestamp):

```text
Topic: v1/gateway/connect
Payload: {"device":"SW01","type":"smart_switch"}

Topic: v1/gateway/telemetry
Payload: {"SW01":[{"ts":1700000000000,"values":{"temperature":28.5,"humidity":65.2,"simulated":true}}]}
```

**Nghiệm thu:** ESP chạy trên thiết bị thật; local và ThingsBoard nhận cùng dữ liệu/seq trong tối thiểu 10 phút. Ngắt Internet nhưng giữ Wi-Fi LAN: local tiếp tục hoạt động. Kết nối lại Internet: cloud tự nhận dữ liệu mới. MVP chưa yêu cầu backfill dữ liệu bị mất khi offline, phải ghi rõ giới hạn này.

### Phase 3 — Bidirectional Control

**Mục tiêu:** Điều khiển công tắc ảo hai chiều; đồng bộ trạng thái xác nhận.

- [ ] Firmware mock khai báo `bool switchState = false`; khi nhận lệnh hợp lệ thì đổi biến, publish `state` và `ack`. Có thể dùng LED tích hợp nếu đã xác minh chân và loại LED; không cần linh kiện ngoài.
- [ ] Node-RED dashboard tạo nút/switch, phát `set_switch`, hiển thị trạng thái pending/confirmed/timeout/offline. Phân biệt cập nhật UI do telemetry với thao tác người dùng, tránh feedback loop.
- [ ] ThingsBoard widget gọi server-side RPC `setSwitch` với boolean. Node-RED subscribe `v1/gateway/rpc`, kiểm tra method và Device ID, map sang `home/SW01/cmd`.
- [ ] Node-RED chờ `ack` có request_id tương ứng; gửi RPC response đúng `device` và RPC ID. Khi timeout/error trả thất bại hoặc không xác định; không báo thành công trước ack.
- [ ] Đưa `switch_state` đã xác nhận lên cả hai dashboard; không hiển thị desired state là reported state. Khi ESP reconnect, lấy lại trạng thái thực tế.
- [ ] Thử điều khiển ThingsBoard từ trình duyệt/thiết bị dùng mạng khác (ví dụ 4G/5G), trong khi gateway vẫn ở nhà.

Ví dụ RPC ThingsBoard:

```text
Incoming topic: v1/gateway/rpc
{"device":"SW01","data":{"id":17,"method":"setSwitch","params":true}}

Response topic: v1/gateway/rpc
{"device":"SW01","id":17,"data":{"success":true,"switch_state":true}}
```

Đối chiếu cấu hình widget và Gateway API theo instance thực tế; nếu dùng `getSwitch`, trả trạng thái xác nhận gần nhất kèm tính hợp lệ/độ mới hoặc truy vấn ESP khi cần.

**Nghiệm thu:** Bật/tắt từ Node-RED và ThingsBoard ít nhất 10 lần mỗi nguồn, ESP phản hồi đúng và cả hai dashboard đồng bộ. Thử gửi lệnh sai, ESP offline, ack timeout, lệnh trùng. Mất Internet vẫn điều khiển local. Không có vòng lặp phát lệnh. Ghi độ trễ quan sát được.

**Checkpoint MVP:** Dừng để review trước khi sang Phase 4. Tại đây hệ thống đã có telemetry uplink và control downlink chạy thật.

### Phase 4 — Device Management và độ ổn định

**Mục tiêu:** Từ một board test chuyển thành nền tảng có thể quản lý nhiều ESP32.

- [ ] Triển khai `info`, `status`, LWT, heartbeat/last_seen, uptime, RSSI và version; kiểm thử offline/reconnect.
- [ ] Tạo registry đơn giản keyed by Device ID, mapping child device ThingsBoard, không hardcode SW01 vào mọi flow.
- [ ] Khi Node-RED hoặc cloud MQTT reconnect, re-announce các child device phù hợp và gửi trạng thái hiện tại. Xử lý `v1/gateway/disconnect` theo trạng thái thật; kiểm tra hành vi online/offline của ThingsBoard thay vì suy diễn từ UI.
- [ ] Hiển thị danh sách thiết bị, thời điểm cập nhật cuối, version và trạng thái kết nối. Phân biệt offline với stale/unknown khi gateway lỗi.
- [ ] Giả lập `SW02` bằng MQTT test script hoặc Node-RED Inject, kiểm tra định danh/command routing độc lập; ghi rõ SW02 là thiết bị mô phỏng, không phải ESP vật lý thứ hai.
- [ ] Tách trạng thái cần lưu bền vững (ví dụ tên thiết bị, lịch hẹn) khỏi trạng thái live và pending RPC. Chỉ thêm persistence khi cần.

**Nghiệm thu:** Gateway xử lý đúng SW01 thật và SW02 giả lập; không gửi nhầm lệnh, hiển thị đúng trạng thái, khởi động lại gateway có thể tự đồng bộ. Một thiết bị offline không ảnh hưởng điều khiển thiết bị còn lại.

### Phase 5 — OTA Firmware Management qua GitHub

**Mục tiêu:** Node-RED điều phối OTA; ESP32 tự kiểm tra và tải firmware từ GitHub qua HTTPS.

#### 5A. Chuẩn bị firmware và release

- [ ] Xác minh flash size và partition table có `otadata`, ít nhất hai app OTA slot phù hợp với binary và framework. Nếu cần thay partition, yêu cầu xác nhận, sao lưu cấu hình và chuẩn bị cách cứu bằng USB.
- [ ] Tách credentials khỏi release binary (ví dụ cấu hình local provision vào NVS qua quy trình USB được ghi rõ). Không dùng binary chứa Wi-Fi password để phát hành công khai.
- [ ] Tạo phiên bản `1.0.0` (5s), `1.1.0` (2s), `1.2.0` (thêm trường telemetry) để có dấu hiệu kiểm chứng OTA.
- [ ] Tạo quy trình build ra app `.bin` tương thích, không dùng nhầm merged flash image/bootloader/partition table; tính kích thước và SHA-256.
- [ ] GitHub Release chứa app binary theo model/hardware; manifest có URL HTTPS thật và hash thật. Nếu repo private, thiết kế xác thực an toàn riêng, không hardcode PAT trong firmware. Chỉ phát hành khi người dùng xác nhận.

Manifest mẫu (placeholder, không sử dụng trực tiếp):

```json
{
  "schema_version": 1,
  "device_type": "smart_switch",
  "hardware_id": "esp32s3-test",
  "version": "1.1.0",
  "firmware_url": "https://github.com/OWNER/REPO/releases/download/v1.1.0/firmware-esp32s3-test.bin",
  "size_bytes": 0,
  "sha256": "REPLACE_WITH_ACTUAL_SHA256",
  "changelog": "Change telemetry interval to 2 seconds"
}
```

Duy trì URL manifest ổn định, ví dụ file `ota/version.json` trên nhánh hoặc endpoint release phù hợp; cập nhật manifest sau khi asset sẵn sàng. Không giả định URL placeholder tải được.

#### 5B. Kiểm tra và cài đặt

```text
Node-RED: Kiểm tra cập nhật
  → MQTT ota/cmd: check
  → ESP tải version.json (HTTPS xác minh chứng chỉ)
  → Kiểm tra version, hardware_id, loại firmware, metadata
  → ESP báo up_to_date / available / failed
  → Node-RED hiển thị kết quả
Node-RED: Cài đặt cập nhật (xác nhận)
  → MQTT ota/cmd: install + target_version
  → ESP kiểm tra lại manifest và đúng phiên bản được duyệt
  → Tải .bin, kiểm tra size/hash và image, ghi slot OTA không hoạt động
  → Chỉ kích hoạt boot slot mới nếu toàn bộ xác minh thành công
  → Reboot, self-test, báo firmware_version mới + kết quả
```

- [ ] So sánh version theo số từng thành phần hoặc quy tắc SemVer phù hợp; không so sánh chuỗi đơn thuần. Không tự downgrade.
- [ ] Kiểm tra TLS certificate, thời gian hệ thống và redirect hợp lệ của GitHub; không dùng insecure TLS. Giới hạn kích thước download và timeout; xử lý ngắt kết nối.
- [ ] Kiểm tra đúng model/hardware, size/hash trước khi kích hoạt firmware. SHA-256 bảo vệ tính toàn vẹn, không thay thế chữ ký xác thực firmware; chữ ký số là hướng tăng cường cần nêu rõ giới hạn MVP.
- [ ] Khi OTA đang chạy, tránh nhận lệnh cập nhật thứ hai và tránh chặn MQTT vô thời hạn; công tắc ảo giữ hành vi dự kiến. Với thiết bị thật, phải có chính sách relay an toàn trước khi OTA.
- [ ] Báo progress (throttle), trạng thái `checking`, `up_to_date`, `available`, `downloading`, `verifying`, `rebooting`, `success`, `failed`; thêm `rolled_back` nếu hỗ trợ thực sự.
- [ ] Node-RED chỉ báo OTA thành công sau khi ESP boot lại, báo đúng version và vượt kiểm tra tối thiểu. Không coi tải xong là đã cập nhật thành công.
- [ ] Rollback tự động chỉ bật/đánh dấu hỗ trợ khi bootloader và framework thực tế được cấu hình, đã test; nếu chưa, tài liệu phải ghi rõ giới hạn và quy trình flash USB khôi phục. Không tự bật secure boot/eFuse trên board thử nghiệm.
- [ ] Cập nhật từng thiết bị; OTA chỉ từ Node-RED local trong phạm vi hiện tại, không cần mở OTA qua ThingsBoard.

**Nghiệm thu:** Kiểm tra không có bản mới; nâng `1.0.0 → 1.1.0`; xác nhận firmware version và chu kỳ telemetry đổi thật. Kiểm tra sai hash, sai hardware, tải lỗi/mất Internet trong lúc tải (trên board test, có USB recovery), lệnh cài trùng. Firmware cũ vẫn chạy nếu cập nhật chưa kích hoạt thành công; ghi rõ kết quả rollback thực tế hoặc `NOT SUPPORTED/NOT RUN`.

### Phase 6 — Dashboard và Smart Automation

**Mục tiêu:** Hoàn thiện sản phẩm để trình diễn, không tăng độ phức tạp trước khi core ổn định.

- [ ] Local dashboard: Overview (số thiết bị, gateway/cloud status), Devices (điều khiển/telemetry), OTA (version/check/install/progress), System (log/trạng thái). Thiết kế mobile-friendly vì điện thoại kiêm gateway.
- [ ] ThingsBoard: giám sát và điều khiển từ xa, trạng thái confirmed, biểu đồ lịch sử; không cần sao chép mọi chức năng quản trị local.
- [ ] Hẹn giờ bật/tắt đơn giản trên Node-RED; xác minh timezone của Android/Node-RED (`Asia/Ho_Chi_Minh`), lưu lịch qua restart nếu có chức năng chỉnh lịch.
- [ ] Scene cơ bản (ví dụ tắt tất cả, chế độ đi ngủ) bằng lệnh tuần tự theo device ID; báo từng thiết bị thất bại, không giả định thành công đồng loạt.
- [ ] Event log tối giản: thời gian, device_id, nguồn lệnh, request_id, kết quả. Giới hạn dung lượng; database, rule engine tổng quát và offline buffering chỉ thêm nếu thật sự cần.

**Nghiệm thu:** Dashboard dễ sử dụng trên điện thoại; cả local/remote điều khiển đúng; lịch và scene hoạt động khi mất Internet (gateway/LAN còn hoạt động). Log phân biệt yêu cầu với kết quả thực thi.

### Phase 7 — Validation và chuẩn bị báo cáo

**Mục tiêu:** Có bằng chứng thực nghiệm và xác định giới hạn của hệ thống.

Tạo `docs/TEST_PLAN.md` theo mục 8, thực hiện kiểm thử và lưu kết quả thực tế. Tạo script MQTT test có thể chạy lại cho payload hợp lệ/sai, routing, duplicate, ack timeout nếu phù hợp. Kiểm thử end-to-end trên thiết bị thật, không chỉ unit test. Đo độ trễ theo cùng một đồng hồ tại Node-RED (publish command → ack) cho local và ghi thêm độ trễ quan sát end-to-end remote nếu đo được; không trộn hai phương pháp đo.

- [ ] Chạy bộ test bắt buộc; ghi phiên bản firmware/gateway/cloud, mạng, điều kiện và số mẫu.
- [ ] Chạy soak test tối thiểu 1 giờ, có thể 24 giờ nếu điều kiện cho phép; kiểm tra Android tắt màn hình, reboot và reconnect.
- [ ] Tạo bảng thống kê latency min/median/p95/max, tỷ lệ thành công, thời gian phục hồi; không bịa số liệu.
- [ ] Export Node-RED flow, ThingsBoard dashboard; hướng dẫn dựng lại và demo.
- [ ] Ghi rõ các giới hạn chưa xử lý: điện thoại là single point of failure, mất điện, giới hạn Android chạy nền, offline cloud history, phạm vi bảo mật lab, rollback nếu chưa hỗ trợ.

**Nghiệm thu:** Có báo cáo test thực tế và bằng chứng (log, screenshot người dùng cung cấp, số liệu); lỗi còn tồn tại được ghi rõ. Có thể tái lập hệ thống từ repo và cấu hình riêng.

### Phase 8 — Integration với hệ thống nhúng thật

**Mục tiêu:** Thay mock bằng công tắc thông minh thật, giữ nguyên xương sống IoT.

- [ ] Nhận firmware từ thành viên nhúng, kiểm tra framework, GPIO, cách đọc công tắc, relay, task/timing và cấu hình board thật. Không tự suy diễn từ firmware mock.
- [ ] Thống nhất `docs/MQTT_PROTOCOL.md`, field/device_type/hardware_id, cách điều khiển và reported state. Nếu cần đổi contract, version hóa và cập nhật adapter có kiểm thử.
- [ ] Thay hàm mock bằng adapter đọc trạng thái/thực thi lệnh của firmware thật. Giữ logic Wi-Fi/MQTT/OTA tách khỏi xử lý nhúng; không chặn task điều khiển thời gian thực bằng network/OTA.
- [ ] Khi công tắc vật lý thay đổi, ESP publish reported state; Node-RED và ThingsBoard đồng bộ không cần polling liên tục.
- [ ] Xác định hành vi khi boot, mất mạng, mất gateway và OTA với thành viên nhúng. Công tắc vật lý phải hoạt động độc lập nếu thiết kế phần cứng/firmware cho phép; không để cloud trở thành điều kiện bật/tắt cơ bản.
- [ ] Test từng thiết bị thật, sau đó nhiều ESP cùng lúc; OTA chỉ dùng firmware đúng hardware. Kiểm thử với tải điện áp thấp trước, không thử tải điện lưới nếu chưa được kiểm tra an toàn bởi người có chuyên môn.
- [ ] Chạy regression test, cập nhật README, kiến trúc thực tế, báo cáo và kịch bản demo cuối.

**Nghiệm thu:** Điều khiển vật lý/local/cloud đồng bộ, mất Internet không ảnh hưởng local, mất gateway không làm mất chức năng vật lý độc lập đã thiết kế; OTA và multi-device chạy đúng trong phạm vi được kiểm thử. Không đánh dấu sản phẩm hoàn thành nếu chưa có firmware thật để tích hợp.

## 8. Ma trận kiểm thử tối thiểu

Các ngưỡng sau là mục tiêu thử nghiệm ban đầu, không phải kết quả đã đo hay cam kết thời gian thực. Điều chỉnh có lý do sau khi lấy baseline. Mọi mục ban đầu là `NOT RUN`.

| ID | Kịch bản | Tiêu chí PASS |
|---|---|---|
| T01 | MQTT local publish/sub | Payload JSON nhận đúng tại Node-RED |
| T02 | Telemetry liên tục 10 phút | Nhận dữ liệu thực tế, đúng ID/schema; ghi số gửi/nhận và mất gói nếu có |
| T03 | ThingsBoard telemetry | Child device đúng, dữ liệu tương ứng local |
| T04 | Local control 10 lần | Ack khớp ID; trạng thái ESP/UI đúng mọi lệnh hợp lệ |
| T05 | Remote control 10 lần | RPC có response, ESP và cả hai UI đồng bộ |
| T06 | Hai UI điều khiển liên tiếp | Không loop, không gán nhầm ack; UI hiển thị trạng thái cuối từ ESP |
| T07 | Mất Internet, giữ LAN | Local telemetry/control tiếp tục, cloud báo mất kết nối hoặc stale |
| T08 | ESP mất Wi-Fi/reconnect | Offline/stale được phát hiện trong ngưỡng cấu hình; khôi phục state |
| T09 | Broker/Node-RED restart | Tự reconnect hoặc khôi phục theo script; không thực thi lệnh cũ |
| T10 | Payload sai và lệnh trùng | Không crash, không đổi trạng thái ngoài ý muốn |
| T11 | ESP offline/ack timeout | UI/RPC không báo thành công giả |
| T12 | Hai Device ID | Không trộn telemetry, không gửi nhầm command |
| T13 | OTA không có bản mới | Báo up_to_date, không reboot |
| T14 | OTA hợp lệ | Boot version mới, hành vi mới, tự báo kết quả |
| T15 | OTA sai hash/model hoặc download lỗi | Từ chối trước kích hoạt firmware sai |
| T16 | OTA rollback/recovery | Kiểm chứng rollback nếu hỗ trợ; nếu không, xác minh USB recovery và ghi giới hạn |
| T17 | Android tắt màn hình | Dịch vụ hoạt động trong thời gian test, hoặc ghi rõ blocker |
| T18 | Chạy liên tục ≥ 1 giờ | Ghi uptime, disconnect, tỷ lệ lệnh thành công và lỗi |
| T19 | Automation local khi offline cloud | Lịch/scene vẫn điều khiển đúng trong LAN |
| T20 | Công tắc vật lý sau tích hợp | Trạng thái được publish và đồng bộ cả hai dashboard |
| T21 | Mất gateway sau tích hợp | Chức năng vật lý độc lập vẫn đúng theo đặc tả đã thống nhất |

Đề xuất lấy ít nhất 30 mẫu cho latency local và remote ở Phase 7 nếu đủ điều kiện. Công bố phương pháp đo, timeout, số lần lỗi; không loại bỏ mẫu lỗi khỏi tỷ lệ thành công. Với RTT đo tại Node-RED, dùng chênh lệch thời gian trên cùng gateway, không trừ timestamp giữa ESP và cloud chưa đồng bộ. p95 chỉ mang tính tham khảo nếu số mẫu nhỏ.

## 9. Mẫu PROGRESS.md cho agent

```markdown
# Project Progress

- Current phase: 0
- Current step: 0.1 — inspect repository and environment
- Overall state: NOT STARTED

## Environment
- Board / flash / upload port: TBD
- Android / Termux / Node.js / Node-RED / Mosquitto: TBD
- ThingsBoard instance: TBD (no token here)

## Phase status
| Phase | Status | Evidence / blocker |
|---|---|---|
| 0 Bootstrap | NOT RUN | |
| 1 Gateway | NOT RUN | |
| 2 Telemetry | NOT RUN | |
| 3 Control | NOT RUN | |
| 4 Device management | NOT RUN | |
| 5 OTA | NOT RUN | |
| 6 Dashboard/automation | NOT RUN | |
| 7 Validation | NOT RUN | |
| 8 Integration | NOT RUN | |

## Last completed step
- Changes:
- Commands and actual results:
- Tests (PASS/FAIL/NOT RUN):
- Evidence path:

## Pending user action / blockers
- None recorded yet.

## Next step
- Inspect existing repo and identify board/toolchain.
```

## 10. Tài liệu chính thức để agent tra cứu

Ưu tiên tài liệu chính thức khớp phiên bản đang cài, không sao chép lệnh cũ một cách máy móc:

- Node-RED on Android: https://nodered.org/docs/getting-started/android
- Node.js compatibility: https://nodered.org/docs/faq/node-versions
- Node-RED security: https://nodered.org/docs/user-guide/runtime/securing-node-red
- FlowFuse Dashboard: https://dashboard.flowfuse.com/
- Mosquitto configuration: https://mosquitto.org/man/mosquitto-conf-5.html
- Mosquitto authentication: https://mosquitto.org/documentation/authentication-methods/
- ThingsBoard Gateway MQTT API: https://thingsboard.io/docs/reference/gateway-mqtt-api/
- ThingsBoard Gateway RPC: https://thingsboard.io/docs/reference/gateway-api/rpc/
- ThingsBoard Gateway telemetry: https://thingsboard.io/docs/reference/gateway-api/telemetry/
- ESP32-S3 OTA: https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/ota.html
- ESP32-S3 HTTPS OTA: https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/esp_https_ota.html
- PlatformIO: https://docs.platformio.org/
- GitHub Releases: https://docs.github.com/en/repositories/releasing-projects-on-github

## 11. Prompt khởi động cho AI agent

Có thể gửi nguyên đoạn sau cùng file này:

> Bạn là AI coding agent phụ trách triển khai phần IoT của đồ án Smart Home. Hãy đọc `SMART_HOME_IOT_IMPLEMENTATION_PLAN.md` và `AGENTS.md` nếu đã có. Kiểm tra repository và `docs/PROGRESS.md` để xác định bước hiện tại. Nếu chưa có tiến độ, bắt đầu Phase 0, bước đầu tiên: khảo sát repo/môi trường và xác minh ESP32-S3. Không làm toàn bộ roadmap trong một lượt. Chủ động viết code, cấu hình, script, build và kiểm thử những phần bạn có thể thực hiện. Với điện thoại Android, ESP32, ThingsBoard và GitHub mà bạn chưa truy cập được, hướng dẫn tôi thao tác từng bước, cung cấp lệnh rõ ràng và yêu cầu đúng loại log cần thiết. Không đoán kết quả, không công khai secrets, không tự làm thay đổi có rủi ro. Sau mỗi bước cập nhật `docs/PROGRESS.md` và nêu tiêu chí nghiệm thu; chỉ tiếp tục khi bước trước đã được xác nhận. Mục tiêu trước mắt là hoàn thành Phase 0–3 bằng ESP32-S3 mock, sau đó mới mở rộng OTA, quản lý thiết bị, dashboard, validation và tích hợp firmware thật. Ưu tiên kiến trúc đơn giản, có thể tái sử dụng và dễ debug.

---

**Quyết định thiết kế ban đầu:** Android/Termux, Mosquitto, Arduino/PlatformIO cho mock, Dashboard 2.0, ThingsBoard Gateway API, MQTT JSON contract và OTA pull từ GitHub là các lựa chọn đề xuất, chưa được xác minh trên thiết bị của người dùng. Model board, phiên bản Android, ThingsBoard instance, khả năng rollback và các thông số mạng là những điểm cần xác minh khi tới phase tương ứng. Không cần thêm phần cứng ở giai đoạn mock; không có yêu cầu hoàn thành mọi tính năng nâng cao trước khi kiểm thử luồng cơ bản.
