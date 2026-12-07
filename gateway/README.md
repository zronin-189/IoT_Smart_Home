# Gateway Smart Home

Runtime kiểm tra trên Android ARM64 gồm Mosquitto 2.1.4, Node.js 24.22.3, npm 12.2.3, Node-RED 5.0.10 và FlowFuse Dashboard 1.38.0. Cài gói npm bên trong thư mục gateway trên Termux bằng `npm install --save-exact node-red@5.0.10 @flowfuse/node-red-dashboard@1.38.0`.

Từ thư mục gateway trên Termux, chạy `sh scripts/configure-mqtt.sh LAN_IP` với địa chỉ IPv4 Wi-Fi của điện thoại. Script tạo cấu hình tại `mqtt/mosquitto.conf` và giữ mật khẩu trong thư mục `mqtt/` của ứng dụng. ACL cho phép `esp` đọc lệnh của SW01 và gửi telemetry, trạng thái và ACK. `gateway` gửi lệnh cho SW01 và đọc phản hồi. Broker lắng nghe ở cổng 1883 trên địa chỉ Wi-Fi được cấu hình và yêu cầu xác thực. Dùng trên LAN tin cậy.

Khi broker đang dừng, chạy `sh scripts/check-mqtt.sh` để thử gửi/nhận, xác thực và ACL. Script dừng broker thử khi kết thúc.

Chạy `sh scripts/gateway.sh start` để khởi động broker và Node-RED. Xem trạng thái bằng `sh scripts/gateway.sh status`, dừng bằng `sh scripts/gateway.sh stop`. Nếu địa chỉ Wi-Fi thay đổi, dừng gateway, chạy lại `configure-mqtt.sh` với địa chỉ mới rồi khởi động lại. Log dịch vụ nằm trong `mqtt/` trên điện thoại.

Editor mở ở `http://LAN_IP:1880/`, Dashboard ở `http://LAN_IP:1880/dashboard/overview`. Dùng các trang **Tổng quan**, **Thiết bị**, **OTA** và **Hệ thống** trong menu điều hướng. Node-RED không yêu cầu đăng nhập và chỉ bind vào địa chỉ Wi-Fi LAN của điện thoại; mọi người cùng mạng có thể mở Editor, dashboard và API. Không chuyển tiếp cổng 1880 ra Internet. Flow kiểm tra JSON từ `home/+/telemetry`, lấy Device ID từ topic và gắn timestamp khi nhận. Trong Editor, mở sidebar Debug và chọn **Telemetry đã kiểm tra**. Dashboard hiển thị số thiết bị online, trạng thái gateway/cloud, `seq` mới nhất, biểu đồ nhiệt độ, điều khiển SW01 và thao tác OTA.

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
