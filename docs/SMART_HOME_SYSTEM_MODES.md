# Cấu trúc hệ thống nhà thông minh trong hai chế độ kết nối

**Bản nháp để chỉnh sửa · 12/12/2026**

Hệ thống có năm tầng. ESP32 trực tiếp đọc module và điều khiển đầu ra. Node-RED xử lý dữ liệu và lệnh trong mạng nội bộ. ThingsBoard bổ sung theo dõi và điều khiển từ xa khi có Internet.

## 1. Cấu trúc năm tầng

| Tầng | Thành phần                                   | Vai trò                                                                                                                                                                         |
| ---- | -------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 5    | ThingsBoard Cloud EU                         | Hiển thị trạng thái, đồ thị, và gửi lệnh điều khiển từ xa về gateway.                                                                                                           |
| 4    | Gateway gồm Mosquitto và Node-RED            | Mosquitto nhận MQTT từ các board trong nhà. Node-RED xử lý dữ liệu, phục vụ dashboard LAN, chuyển lệnh và đồng bộ với ThingsBoard. Bản đang dùng chạy trên laptop.              |
| 3    | ESP32 thường trong nhà và ESP32-S3 trong nhà | ESP32 thường trao đổi trực tiếp với gateway qua MQTT trên Wi-Fi. ESP32-S3 cũng dùng MQTT và làm cầu nối ESP-NOW cho board ngoài trời. Mỗi board có cổng J3 và J4 để gắn module. |
| 2    | ESP32 thường ngoài trời                      | Đọc module và xử lý điều khiển tại chỗ. Gửi dữ liệu và nhận lệnh qua ESP-NOW với ESP32-S3. Có hai cổng J3 và J4.                                                                |
| 1    | Module công tắc và cảm biến                  | Module công tắc dùng để bật/tắt LED. Các loại tải khác sẽ bổ sung theo module và mạch đóng cắt phù hợp. DHT11 đo nhiệt độ và độ ẩm.     |

### Cổng đa năng J3/J4

- Mỗi cổng được xác định bằng **board + cổng**, ví dụ `Ngoài trời / J3` và `Trong nhà · Board S3 / J3`.
- ESP32 đọc ADC từ điện áp nhận diện do biến trở trên module thiết lập. Từ giá trị đó, firmware chọn cách đọc hoặc điều khiển phù hợp với loại module. Bảng phân chia dải ADC sẽ bổ sung sau khi nhóm chốt các module.
- Khi board còn liên lạc nhưng cổng trống hoặc chưa có thông tin nhận diện, dashboard hiện **Chưa nhận trạng thái**. Khi gateway chưa thấy board hoặc tín hiệu hiện diện đã hết hạn, các cổng của board hiện **Mất kết nối**.
- Theo thiết kế, mỗi module công tắc có hai kênh độc lập, mỗi kênh có điều khiển Bật/Tắt. Ở bản thử hiện tại, ngoài trời J3 dùng ID MQTT `SW01` và J4 dùng `SW02`. Mỗi cổng ngoài trời mới có một kênh điều khiển đã ánh xạ.
- Khi nhận mẫu DHT11 hợp lệ, Node-RED đưa nhiệt độ (°C) và độ ẩm (%) vào đúng ô board/cổng và đưa mẫu vào tab **Lịch sử DHT11**. Khả năng nhận DHT11 trên các cổng trong nhà vẫn cần nghiệm thu firmware và phần cứng.

### OLED và đo dòng tại ESP32-S3

Theo thiết kế, OLED và ACS712 được nối với ESP32-S3. ACS712 cung cấp tín hiệu đo dòng để phục vụ phần tính năng lượng. Chân nối, hiệu chuẩn và cách tính năng lượng cần chốt cùng phần cứng thực tế.

OLED hiển thị **chế độ hiện tại** (bình thường hoặc dự phòng) và **thời điểm cập nhật lần cuối từ gateway**. Mốc thời gian do gateway cung cấp theo thiết kế có RTC. Khi chạy dự phòng, OLED giữ mốc cập nhật gần nhất và hiển thị thêm số board nhánh đang phản hồi qua ESP-NOW. Vị trí RTC và cách giữ mốc qua lần khởi động lại sẽ chốt khi triển khai.

## 2. Có Internet

Router cung cấp Wi-Fi cho gateway và hai board trong nhà, đồng thời cho gateway kết nối ra ThingsBoard Cloud EU. Người dùng trong nhà có thể mở dashboard Node-RED qua LAN. Người dùng ở ngoài mạng có thể mở dashboard ThingsBoard qua Internet.

```mermaid
flowchart BT
    M1["Module J3/J4 ngoài trời"] <-->|GPIO, ADC| OUT["ESP32 thường ngoài trời"]
    M2["Module J3/J4 trong nhà"] <-->|GPIO, ADC| IN["ESP32 thường trong nhà"]
    M3["Module J3/J4 trên S3"] <-->|GPIO, ADC| S3["ESP32-S3 trong nhà"]
    S3 --> OLED["OLED · Chế độ và lần cập nhật"]
    ACS["ACS712 · Cảm biến dòng"] -->|ADC| S3
    OUT <-->|ESP-NOW| S3
    IN <-->|MQTT qua LAN| GW["Laptop · Mosquitto và Node-RED"]
    S3 <-->|MQTT qua LAN| GW
    LOCAL["Điện thoại hoặc máy tính trong LAN"] <-->|Dashboard Node-RED| GW
    GW <-->|MQTT qua Internet| TB["ThingsBoard Cloud EU"]
    REMOTE["Người dùng từ xa"] <-->|Dashboard ThingsBoard| TB
```

**Dữ liệu đi lên.** Module → ESP32 phụ trách → gateway → Node-RED và ThingsBoard. Đối với module ngoài trời, dữ liệu đi thêm một chặng ESP-NOW qua S3 trước khi tới gateway.

**Lệnh đi xuống.** Lệnh từ ThingsBoard về Node-RED qua RPC, hoặc xuất phát ngay từ dashboard Node-RED. Node-RED gửi MQTT đến board đích. Nếu đích ở ngoài trời, S3 chuyển lệnh qua ESP-NOW. Board thực thi gửi xác nhận (ACK) và trạng thái phản hồi trở lại để dashboard cập nhật.

## 3. Mất Internet nhà mạng — điều khiển qua web của S3

Đây là **thiết kế dự phòng mới**, chưa triển khai và nghiệm thu. Khi mất đường Internet của nhà mạng, ESP32-S3 chuyển sang chế độ dự phòng, phát Wi-Fi riêng và phục vụ trang web điều khiển ngay trên board. Người dùng nối điện thoại vào Wi-Fi do S3 phát và mở địa chỉ IP nội bộ của S3. Trong chế độ này, đường điều khiển được chuyển sang web của S3, còn ThingsBoard tạm thời không nhận dữ liệu mới hoặc chuyển lệnh về hệ thống qua gateway.

```mermaid
flowchart LR
    PHONE["Điện thoại · Trình duyệt"] <-->|Wi-Fi do S3 phát| S3["ESP32-S3 · Web điều khiển"]
    S3 <-->|ESP-NOW| OUT["ESP32 thường ngoài trời"]
    S3 <-->|ESP-NOW| IN["ESP32 thường trong nhà"]
    S3 <-->|GPIO, ADC| M3["Module J3/J4 trên S3"]
    OUT <-->|GPIO, ADC| M1["Module J3/J4 ngoài trời"]
    IN <-->|GPIO, ADC| M2["Module J3/J4 trong nhà"]
    S3 --> OLED["OLED · Chế độ, lần cập nhật và số board nhánh"]
```

S3 điều khiển trực tiếp các module trên J3/J4 của mình. Với module trên hai board nhánh, S3 định tuyến lệnh theo **board + cổng**, nhận ACK và cập nhật trạng thái trên web. Hai board nhánh cần cùng kênh ESP-NOW với S3 và còn trong tầm liên lạc.

### Tự chuyển về chế độ bình thường

1. Trong lúc phục vụ web dự phòng, S3 định kỳ thử kết nối lại Wi-Fi nhà và broker MQTT.
2. S3 chỉ chuyển về chế độ bình thường khi nhận được tín hiệu mới từ gateway xác nhận Node-RED và kết nối ThingsBoard đã sẵn sàng. Nếu chưa đạt điều kiện, S3 tiếp tục phục vụ web dự phòng.
3. Khi đường chính ổn định, S3 và ESP32 thường trong nhà quay lại đường MQTT qua router. Board ngoài trời tiếp tục đi qua S3 bằng ESP-NOW. S3 dừng Wi-Fi dự phòng sau khi xác nhận đường điều khiển chính hoạt động. OLED cập nhật chế độ và thời điểm đồng bộ mới.

**Điểm cần nghiệm thu:** mô phỏng mất đường Internet của nhà mạng, mở web trên điện thoại, gửi lệnh đến đúng board/cổng và kiểm tra ACK. Sau đó khôi phục Internet, kiểm tra S3 tự đóng mạng dự phòng và hệ thống gửi/nhận trở lại qua Node-RED và ThingsBoard. Cần kiểm tra thêm tác động lên ESP-NOW nếu kênh radio thay đổi khi S3 kết nối lại router.
## 4. Kế hoạch kết hợp hai chế độ

Mục tiêu là để S3 tự chọn đường hoạt động phù hợp, giữ điều khiển cục bộ dùng được khi đường cloud hoặc mạng Wi-Fi nhà không sẵn sàng. Chế độ bình thường tiếp tục dùng router, MQTT, Node-RED và ThingsBoard. Chế độ dự phòng dùng Wi-Fi do S3 phát, web nội bộ và ESP-NOW tới hai board nhánh.

### Các trạng thái và điều kiện chuyển

- **Bình thường:** S3 kết nối router, MQTT broker và nhận heartbeat mới từ gateway báo đường Node-RED–ThingsBoard sẵn sàng.
- **Đang kiểm tra đường chính:** một trong các heartbeat hoặc xác nhận cloud quá hạn. S3 chưa tuyên bố đã mất mạng, tiếp tục thử lại trong khoảng chờ cấu hình được.
- **Dự phòng nội bộ:** S3 vẫn không nhận xác nhận đường chính sau khoảng chờ. S3 bật hoặc giữ Wi-Fi nội bộ và web, rồi phục vụ điều khiển trên các board/cổng còn liên lạc.
- **Đang khôi phục:** S3 kiểm tra lại router, MQTT và heartbeat gateway. Chỉ trở về Bình thường sau một chuỗi xác nhận liên tiếp để tránh đổi chế độ liên tục khi mạng chập chờn.

Các khoảng timeout, chu kỳ kiểm tra và số lần xác nhận liên tiếp sẽ được đặt thành hằng số có tên, ghi lên serial và điều chỉnh sau khi đo trên mạng thật. Mất liên lạc ESP-NOW với một board được thể hiện riêng thành board mất kết nối, không tự xem là mất Internet.

### Lộ trình triển khai

| Bước | Phạm vi | Kết quả và tiêu chí đạt |
|---|---|---|
| 1. Chốt hợp đồng trạng thái | Quy định heartbeat giữa gateway và S3, trạng thái kết nối broker/cloud, timeout, số lần xác nhận, mã nguyên nhân chuyển chế độ và dữ liệu hiển thị. | Có bảng chuyển trạng thái và log serial rõ nguyên nhân; trạng thái mạng không bị suy ra chỉ từ việc MQTT vừa ngắt. |
| 2. Ổn định chế độ bình thường | Xác nhận S3 và ESP32 thường trong nhà kết nối MQTT qua router; S3 tiếp tục cầu nối ESP-NOW cho board ngoài trời; gateway báo trạng thái ThingsBoard cho S3. | Dashboard Node-RED và ThingsBoard điều khiển đúng từng board/cổng; ACK và trạng thái thực khớp; không có lệnh lặp do reconnect. |
| 3. Ghép web dự phòng vào firmware S3 | Tích hợp web nội bộ vào firmware vận hành, tránh hai ứng dụng firmware riêng. Cấp trạng thái và lệnh qua cùng lớp board/cổng đang dùng; xác thực điều khiển trong LAN nội bộ. | Trình duyệt trên điện thoại đọc được trạng thái; lệnh có ACK; giao diện phân biệt board offline, cổng trống, module không hợp lệ và trạng thái chưa biết. |
| 4. Quản lý Wi-Fi và ESP-NOW | Chọn cấu hình AP+STA khi router còn thấy được nhưng Internet/gateway lỗi, và AP khi không có router. Bảo đảm S3, điện thoại và ESP-NOW có thể hoạt động đồng thời. | Thử kênh Wi-Fi/ESP-NOW thực tế, xác nhận cả hai board nhánh vẫn nhận lệnh và trả ACK trong từng kiểu mạng. Nếu không thể giữ đồng thời, hiển thị giới hạn rõ và chọn cấu hình đã nghiệm thu. |
| 5. Chuyển sang dự phòng | Khi mất xác nhận từ gateway quá timeout, bật web nội bộ và thông báo chế độ mới trên OLED/serial. Không để mất hoặc giả ACK cho lệnh đang chạy. | Ngắt riêng Internet nhà mạng trong khi Wi-Fi LAN còn, rồi kiểm tra web nội bộ và ESP-NOW. Sau đó tắt router Wi-Fi và kiểm tra cấu hình AP độc lập. |
| 6. Trở về bình thường | Dò router và broker theo chu kỳ. Yêu cầu gateway xác nhận ThingsBoard sẵn sàng liên tục trước khi chuyển. Đồng bộ trạng thái thực từ các board trước khi mở điều khiển cloud trở lại. | Khôi phục Internet và thử riêng khởi động lại router/gateway. S3 trở về MQTT sau xác nhận; trạng thái dashboard hội tụ với phản hồi thiết bị, không phát lại lệnh cũ. |
| 7. Kiểm tra bền và khởi động lại | Lặp mất mạng/khôi phục, khởi động lại S3 ở từng trạng thái, thử mất riêng một nhánh ESP-NOW và kiểm tra log/OLED. | Không kẹt ở trạng thái chuyển, không có xung đầu ra ngoài ý muốn, điều khiển còn lại tiếp tục hoạt động; nguyên nhân lỗi đọc được từ serial. |

### Trình tự nghiệm thu

1. **Đường chính:** router, MQTT, Node-RED, ThingsBoard, board trong nhà và board ngoài trời đều online. Điều khiển từng cổng, đối chiếu ACK, opto và trạng thái trên hai dashboard.
2. **Mất Internet nhà mạng:** giữ Wi-Fi/router nội bộ hoạt động nhưng chặn đường Internet. Xác nhận S3 nhận biết gateway/cloud không còn sẵn sàng, web nội bộ điều khiển được cả hai board qua ESP-NOW, và Node-RED LAN còn hoạt động nếu gateway vẫn trong LAN.
3. **Mất Wi-Fi router:** tắt router. Điện thoại nối vào AP của S3; thử web và điều khiển cả hai board nhánh.
4. **Khôi phục:** bật router/Internet lại. Xác nhận S3 chờ gateway/cloud sẵn sàng, đồng bộ trạng thái rồi mới chuyển về MQTT. Thử lệnh từ Node-RED và ThingsBoard.
5. **Độ ổn định:** lặp lại chuyển đổi và khởi động lại S3; ghi thời gian chuyển, trạng thái board/cổng, ACK/opto và log lỗi.

Mỗi bước chỉ được xem là đạt khi có bằng chứng lưu trong docs/PROGRESS.md và bảng kiểm thử của bước đó. Khi kiểm tra tải thật, chỉ dùng LED/công tắc thử đã xác nhận an toàn; chưa nối tải điện lưới.

### Việc chưa chốt trước khi tích hợp

- Gateway phát heartbeat nào để khẳng định cả Node-RED lẫn ThingsBoard đã sẵn sàng, và gateway đặt trạng thái đó ở đâu.
- S3 giữ đồng thời AP, STA và ESP-NOW trên kênh nào với thư viện/phiên bản đang dùng.
- Mật khẩu và thời hạn phiên điều khiển web nội bộ.
- Quy tắc ưu tiên khi người dùng gửi lệnh cùng lúc từ web dự phòng và gateway.
- Cách hiển thị trạng thái khi một cổng hoặc một board nhánh không phản hồi.
- Chu kỳ timeout/retry cuối cùng sẽ chọn từ kết quả đo, không chốt theo giả định.

Người dùng dự kiến cắm đủ ba board (ESP32 trong nhà, ESP32-S3 trong nhà và ESP32 ngoài trời) trước khi bắt đầu cấu hình và nghiệm thu phần cứng. Trước thời điểm đó, chỉ hoàn thiện tài liệu và rà soát phần mềm trên máy.
