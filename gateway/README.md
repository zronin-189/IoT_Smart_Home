# Gateway Smart Home

## Laptop: đổi giữa Wi-Fi nhà và hotspot

Sau khi đổi mạng, chạy `sh gateway/scripts/check-laptop-network.sh wlp4s0` từ gốc repo. Có thể thêm IP LAN của S3 làm đối số thứ hai để kiểm tra chế độ S3 và danh sách board ESP-NOW. Script chỉ đọc trạng thái.

1. **Broker trên laptop.** IP Wi-Fi do DHCP cấp. Nếu Mosquitto còn nghe IP cũ, chạy `sudo systemctl restart mosquitto` rồi chạy lại script. Kiểm tra có listener tại IP mới và loopback `127.0.0.1:1883`. Không đổi ACL hay tài khoản khi chỉ đổi Wi-Fi. Node-RED trên laptop dùng broker loopback nên không cần sửa IP trong flow.
2. **S3 và ESP32 trong nhà.** Hai board phải dùng cùng mạng với laptop. Dùng serial `WIFI HOTSPOT` để thử riêng hotspot, hoặc `WIFI AUTO` để quay lại tự chọn mạng. Chỉ cần nhập lại thông tin nếu SSID, mật khẩu hoặc địa chỉ broker đã lưu thay đổi. Xem [quy trình cấu hình qua USB](../firmware/NETWORK_PROVISIONING.md). Lần thử này laptop có IP hotspot `10.74.21.165`. Đối chiếu lại sau mỗi lần đổi mạng vì DHCP có thể cấp IP khác.
3. **ESP32 ngoài trời.** Board chỉ dùng ESP-NOW. Khi S3 đổi Wi-Fi, kênh radio có thể đổi theo. Firmware Outdoor hiện quét kênh lúc khởi động. Nếu Outdoor biến mất, khi AP dự phòng của S3 đang phát thì reset Outdoor một lần để nó quét lại. Không cần nhập Wi-Fi hoặc nạp app lại chỉ vì đổi kênh.
4. **ThingsBoard.** Dashboard và token dùng chung qua các mạng. Nếu ESP đã có bản tin MQTT nhưng S3 báo `gateway_ready=false`, kiểm tra phiên MQTT ThingsBoard trong gateway và tín hiệu `home/gateway/status`. Kiểm tra mẫu mới theo dấu thời gian trong Latest telemetry. Node-RED mở được hoặc MQTT LAN hoạt động chưa đủ để kết luận cloud đã sẵn sàng.

Hai việc còn cần tự động hóa là cập nhật listener theo IP mới của laptop và để Outdoor tự bám kênh S3 khi mạng đổi hoặc khi S3 đã tắt AP dự phòng.

Runtime kiểm tra trên Android ARM64 gồm Mosquitto 2.1.4, Node.js 24.22.3, npm 12.2.3, Node-RED 5.0.10 và FlowFuse Dashboard 1.38.0. Cài gói npm bên trong thư mục gateway trên Termux bằng `npm install --save-exact node-red@5.0.10 @flowfuse/node-red-dashboard@1.38.0`. Adapter ThingsBoard cũng cần gói `mqtt` trong thư mục gateway.

Từ thư mục gateway, chạy `sh scripts/configure-mqtt.sh` để tự lấy interface có default route, hoặc truyền interface cụ thể, ví dụ `sh scripts/configure-mqtt.sh wlp4s0`. Cấu hình tạo hai listener có xác thực: loopback cho Node-RED và Wi-Fi interface cho ESP32. Interface giữ tên ổn định khi laptop đổi mạng Wi-Fi, còn địa chỉ IPv4 được DHCP cấp linh động. ACL hiện hành tiếp tục giới hạn topic của `esp`, `gateway` và `simulator`.

Khi broker đang dừng, chạy `sh scripts/check-mqtt.sh` để thử gửi/nhận, xác thực và ACL. Script dừng broker thử khi kết thúc.

Chạy `sh scripts/gateway.sh start` để khởi động broker và Node-RED. Xem trạng thái bằng `sh scripts/gateway.sh status`, dừng bằng `sh scripts/gateway.sh stop`. Khi laptop sang Wi-Fi khác, restart Node-RED để nó bind vào IPv4 mới; broker giữ listener theo interface nên không cần sinh lại cấu hình. ESP32 dùng hostname mDNS của laptop (`hostnamectl --static` + `.local`) thay vì IPv4 cụ thể. Kiểm tra tên trên laptop bằng `avahi-resolve-host-name -4 "$(hostnamectl --static).local"`; mDNS cần được mạng Wi-Fi cho phép. Log dịch vụ nằm trong `mqtt/`.

Editor mở ở `http://LAN_IP:1880/`, Dashboard ở `http://LAN_IP:1880/dashboard/`. Dashboard hiện có các trang Smart Home, Lịch sử DHT11, Tổng quan, HMI, Hệ thống, Topology (MOCK) và Điều khiển cũ. Trang Smart Home hiển thị trạng thái từng board/cổng, nút công tắc khi cổng nhận diện đúng module, và nhiệt độ/độ ẩm DHT11. Trang OTA chỉ mô phỏng cập nhật phiên bản. Dùng [flows.json](flows.json) để triển khai.

Flow export cũng có trang **Topology (MOCK)** theo Home → Room → Node → Channel. Trang này chỉ chạy fixture cục bộ, được gắn nhãn MOCK và nút điều khiển chỉ đổi state giả lập; nó không publish MQTT, không điều khiển ESP32 và không ghi lên ThingsBoard. Chưa triển khai trang này lên Termux trong checkpoint R0-IOT.

Trong nhóm **Công tắc ảo**, nút **Bật** và **Tắt** gửi lệnh riêng. **Trạng thái SW01** hiển thị dữ liệu thật từ ESP và tình trạng lệnh gần nhất. Gateway chờ tối đa 3 giây cho ACK trùng ID. Khi hết thời gian, trạng thái báo gần nhất vẫn có thể thay đổi nếu ESP đã áp dụng lệnh và gateway đã nhận bản tin `state`.

Trang **Hệ thống** hiển thị tối đa 10 event gần nhất của lệnh công tắc. Mỗi lệnh có dòng `request` và dòng `result` cùng `request_id`, thiết bị, nguồn lệnh và thời gian UTC. Gateway giữ tối đa 50 event trong RAM; lịch sử bị xóa khi Node-RED khởi động lại hoặc deploy lại flow.

## ThingsBoard Cloud EU

Bật **Is gateway** cho thiết bị đại diện Node-RED trên ThingsBoard. Lưu Access Token riêng vào `mqtt/thingsboard.token` trong Termux, quyền `600`, rồi khởi động lại gateway. Node **Control SW01 and sync with ThingsBoard** hiển thị `online` khi MQTT TLS đã kết nối và đăng ký topic RPC. Dữ liệu hiển thị trên child device `SW01`. Khi kết nối cloud gián đoạn, dashboard LAN tiếp tục hoạt động. Khi kết nối lại, cloud nhận mẫu mới và trạng thái công tắc ESP báo gần nhất. Mẫu telemetry thu trong thời gian offline không được gửi bù.

Trong dashboard ThingsBoard, thêm hai **RPC Button** trỏ tới alias của child device **SW01**. Đặt **RPC method** là `setSwitch` ở cả hai. Đặt **RPC method params** là `true` cho nút **Bật** và `false` cho nút **Tắt**. Tắt **Is one way command** và **RPC request persistent**. Để hiển thị trạng thái xác nhận từ ESP, thêm widget **Latest Values** của SW01 với key `switch_state`. [Cài đặt RPC Button](https://thingsboard.io/iot-hub/widgets/rpc-button/)

## Hẹn giờ SW01

Trên trang **Thiết bị**, nhập giờ bật và/hoặc giờ tắt ở biểu mẫu **Hẹn giờ SW01** theo giờ Việt Nam. Để trống một trường để tắt lịch tương ứng; hai giờ phải khác nhau. Lịch chạy hằng ngày qua cùng bộ điều khiển và ACK của SW01. Chỉ dữ liệu lịch được lưu trong context store `file`; context mặc định khác vẫn ở RAM. Sau khi lưu, đợi ít nhất 30 giây trước khi khởi động lại Node-RED để context store kịp flush. Nếu gateway dừng đúng lúc đến giờ, lệnh bị bỏ qua và không chạy bù khi khởi động lại.

## Cảnh

Trên trang **Thiết bị**, **Tắt tất cả** gửi lệnh OFF lần lượt theo Device ID. Kết quả của từng thiết bị hiển thị riêng; thiết bị offline, bận, từ chối hoặc timeout được báo là thất bại và không ngăn các thiết bị sau được thử.

## Báo cáo kiểm thử Wi-Fi

Chạy `npm ci --prefix gateway` để cài các thư viện của gateway theo lockfile. Node-RED cần nạp `settings.js.example` đã cấu hình cho môi trường của bạn, hoặc có mục `evidence` tương ứng trong `functionGlobalContext` của cấu hình đang dùng.

Mở **Chẩn đoán & Kiểm thử** tại `/dashboard/test-evidence`. Bấm **Bắt đầu** để ghi và **Kết thúc** khi xong. Chọn phiên để tải một workbook Excel gồm **Trạng thái thiết bị** và **Nhật ký sự kiện**, hoặc tải riêng một trong hai CSV. Ngày và giờ xuất theo UTC+7. File ghi gốc nằm trong thư mục dữ liệu cục bộ `gateway/mqtt/evidence/wifi-csv/` theo mặc định.
