# Checklist nghiệm thu phần cứng nhà thông minh

Gateway buổi thử: laptop chạy Node-RED và Mosquitto. ESP32 thường trong nhà kết nối MQTT trực tiếp. ESP32 thường ngoài trời đi qua ESP-NOW tới S3, rồi qua MQTT tới gateway.

Trước khi chạy, ghi build đang nạp, tên/MAC từng board, IP broker và bảng **board → P1/P2 → module → ID kênh**. Nếu dùng quy ước SW01 trong nhà và SW02 ngoài trời, xác nhận đúng ánh xạ trên cả hai dashboard. Mỗi bo công tắc có hai kênh độc lập. Chỉ cấp nguồn hoặc thử mức nhận diện khi đã xác nhận sơ đồ chân và mức điện áp của phần cứng thực.

Đánh dấu **Đạt / Trượt / Chưa thử**. Với ca trượt, ghi thời điểm, board/cổng/kênh, trạng thái LED thực tế và log hoặc ảnh dashboard. Lặp hàng tương ứng cho mỗi board, cổng hoặc kênh có mặt.

| Mục | Thao tác | Kết quả cần đạt | Kết quả / bằng chứng |
|---|---|---|---|
| 1. Kết nối | Bật gateway và các board, xem Serial và Node-RED | ESP32 trong nhà và S3 kết nối MQTT. Board ngoài trời gửi được dữ liệu qua S3. Dashboard phân biệt đúng nguồn dữ liệu | |
| 2. Nhận diện cổng | Thử P1 và P2 lần lượt với cổng trống, module hợp lệ, mức ID không hợp lệ đã xác nhận an toàn, rồi rút module | Báo đúng trạng thái và loại module. Cổng còn lại không đổi. Cổng không hợp lệ không bật LED. Sau khi rút, dữ liệu cũ không còn được hiển thị như dữ liệu đang hoạt động | |
| 3. Công tắc tại chỗ | Bật rồi tắt từng công tắc trên mỗi bo | Chỉ LED cùng kênh đổi. Node-RED và ThingsBoard cập nhật theo trạng thái board báo về | |
| 4. Lệnh Node-RED | Bật rồi tắt từng kênh, có cả kênh trong nhà và ngoài trời | Đúng LED đổi, kênh bên cạnh giữ nguyên. Serial board đích và dashboard khớp. Với board ngoài trời, có bằng chứng lệnh và phản hồi qua S3 | |
| 5. Lệnh ThingsBoard | Thực hiện lại trên ThingsBoard rồi đổi trạng thái từ Node-RED | LED và trạng thái báo về khớp ở cả hai dashboard. Nếu log có ACK, đối chiếu cùng request_id. Lệnh không phản hồi không được hiện thành công | |
| 6. DHT11 | Cắm module đã xác nhận và theo dõi nhiệt độ/độ ẩm | Có mẫu mới, đúng board/cổng, đúng đơn vị trên dashboard. Rút module thì ngừng có mẫu hợp lệ mới | |
| 7. OLED | Thay đổi trạng thái trên ESP32 trong nhà và ngoài trời, rồi xem OLED | Gateway gửi gói tổng hợp về S3. OLED cập nhật cả hai nguồn và hiển thị đúng giá trị hoặc trạng thái theo trang đã cấu hình | |
| 8. ACS712 | Thử không tải và tải DC đã xác nhận, đối chiếu với đồng hồ tham chiếu nếu có | Dòng thay đổi theo tải và hiển thị đúng đơn vị. Nếu nghiệm thu năng lượng, ghi điện áp sử dụng, thời gian đo và sai số so với tham chiếu. Chưa có chuẩn đo thì chỉ kết luận đã thấy phản hồi, chưa kết luận độ chính xác | |
| 9. Khôi phục | Tắt rồi bật riêng board ngoài trời, thử lệnh trong lúc mất kết nối và sau khi nối lại | Lệnh lúc mất kết nối báo lỗi hoặc timeout. Kênh trong nhà vẫn dùng được. Sau khi nối lại, board ngoài trời báo trạng thái hiện tại và nhận lệnh mới | |
| 10. Quang trở (nếu có) | Chiếu sáng và che sáng | Giá trị thay đổi theo chiều đã xác nhận của mạch. Dashboard ghi đúng nguồn. Chưa lắp thì ghi Chưa thử | |

Chốt buổi thử bằng một cặp bật/tắt thành công cho từng kênh đã lắp từ cả hai dashboard, cùng bằng chứng LED thật và trạng thái phản hồi. Mục nào chưa lắp hoặc chưa đo thì ghi rõ để nghiệm thu sau.
