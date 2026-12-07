# Hỏi nhanh về phần cứng nhà thông minh

Dùng phần trong khung dưới để nhắn bạn. Trả lời ngắn, gửi ảnh hoặc ghi “chưa biết” đều được. Không cần điền đúng thuật ngữ kỹ thuật. Đừng gửi mật khẩu Wi-Fi, mật khẩu MQTT hay token ThingsBoard.

---

## Tin nhắn gửi bạn

> Ê, mình đang chuẩn bị ghép phần ESP32 và mấy công tắc/cảm biến của bạn vào hệ thống nhà thông minh đang có. Để khỏi phải hỏi đi hỏi lại, bạn giúp mình trả lời những gì biết nhé. Câu nào chưa rõ thì ghi “chưa biết”, hoặc gửi ảnh/sơ đồ/code mẫu cũng được.
>
> **1. Có những board nào và mỗi board làm gì?**
> Mình đang hiểu dự kiến có 4 board ESP32. Bạn ghi giúp board nào đặt ở đâu, nối Wi-Fi trực tiếp hay phải đi nhờ board khác. Nếu có board nối nhờ, nó nhờ board nào? Vẽ tay sơ đồ cũng được.
>
> **2. Board và đồ gắn vào board là loại nào?**
> Gửi ảnh hoặc tên in trên từng board ESP32, công tắc, cảm biến và các module khác. Nếu có sơ đồ nối dây, ảnh chân cắm hoặc danh sách linh kiện thì gửi kèm nhé. Mình chưa cần bạn tháo hay đo gì thêm.
>
> **3. Trên mỗi board sẽ cắm những gì?**
> Ví dụ: công tắc ở cổng nào, cảm biến nhiệt độ ở đâu, có mấy vị trí để cắm thêm đồ. Nếu chưa biết tên chân thì chụp ảnh hoặc đánh số các cổng cũng được. Các vị trí đó có tên cố định không, hay cắm đâu cũng được?
>
> **4. Khi cắm/rút công tắc thì code của bạn biết và báo ra sao?**
> Mình nghe là code nhận ra loại công tắc dựa vào mức điện áp đã cài sẵn. Bạn không cần giải thích thuật toán nếu chưa tiện; chỉ cần cho biết code nhận ra những loại nào và gửi mình ví dụ thông tin nó báo khi: vừa khởi động, cắm đúng loại, rút ra, cắm nhầm loại hoặc không nhận ra. Nếu có thể, gửi vài dòng log hoặc tin nhắn mẫu từ code.
>
> **5. Code và cách chạy thử**
> Code nằm ở đâu (GitHub, máy tính hay chỗ khác)? Bạn đang dùng Arduino IDE hay PlatformIO? Nếu biết thì gửi cách build/chạy. Có bản giả lập hoặc cách thử mà chưa cần cắm phần cứng không?
>
> **6. Các board nói chuyện với nhau và với Internet thế nào?**
> Board nào tự nối Wi-Fi? Board nào gửi dữ liệu qua board khác? Hai board liên lạc bằng cách nào, nếu đã chọn rồi? Khi Wi-Fi hoặc board trung gian mất kết nối thì công tắc có còn bật/tắt tại chỗ được không?
>
> **7. Màn hình OLED dùng để làm gì?**
> Màn hình gắn ở board nào? Bạn muốn nó hiện gì: trạng thái kết nối, loại công tắc đang cắm, nhiệt độ, lỗi, hay nội dung khác? Có nút bấm để đổi màn hình hoặc điều khiển không, hay chỉ để xem? Nếu chưa rõ ý định ban đầu thì kể lại ý tưởng lúc chọn màn hình cũng được. Gửi ảnh hoặc tên màn hình nếu có nhé.
>
> **8. Khi khởi động hoặc gặp lỗi thì thiết bị nên làm gì?**
> Ví dụ: công tắc giữ trạng thái cũ hay tắt; mất Wi-Fi thì điều khiển tại chỗ còn dùng được không; cắm nhầm module thì báo gì? Có tải điện nào định nối để demo không? Nếu có, cho biết loại tải và ai phụ trách kiểm tra cách đấu an toàn.
>
> **9. Có ảnh hoặc ví dụ nào gửi kèm được không?**
> Hữu ích nhất là sơ đồ nối dây, ảnh board và OLED, tên các module, vài dòng log/tin nhắn mẫu khi cắm/rút và khi bật/tắt. Nhớ che thông tin riêng nếu trong ảnh/log có.
>
> **10. Phần đo điện năng**
> Phần này mình để bàn sau, bạn chưa cần chuẩn bị hay quyết định gì bây giờ.
>
> Cảm ơn nhé. Chỗ nào chưa chốt cứ ghi “chưa biết”, mình sẽ dựa vào đó để chuẩn bị tiếp chứ không tự đoán.

---

## Mẫu trả lời ngắn

Có thể sao chép mẫu này cho mỗi board; điền được phần nào thì điền:

```text
Board số / tên gọi:
Đặt ở đâu, dùng làm gì:
Ảnh hoặc tên board:
Nó tự nối Wi-Fi hay nối nhờ board nào:
Các công tắc/cảm biến cắm vào:
Tên hoặc số của từng cổng:
Khi cắm/rút, code báo gì:
Code nằm ở đâu, dùng công cụ gì để chạy:
OLED gắn ở đây không; nếu có thì muốn hiện gì:
Khi mất Wi-Fi hoặc khởi động lại, công tắc làm gì:
Điều chưa biết:
Tệp/ảnh/log gửi kèm:
```

## Ghi chú tích hợp hiện tại

- Đang giữ nguyên hệ thống nền: ESP32 → điện thoại Android chạy gateway → ThingsBoard.
- Bản chuẩn bị dùng 4 board làm ví dụ; board nào nối trực tiếp hay qua board trung gian còn chờ xác nhận.
- Phần nhận dạng loại công tắc do code tầng thiết bị của bạn phụ trách. Gateway sẽ nhận kết quả mà code báo, không tự đặt ngưỡng điện áp hay đoán chân cắm.
- Khi rút công tắc, dự kiến vẫn giữ vị trí của nó trên dashboard và báo đã rút/không rõ; không tự ẩn vị trí đó. Có thể điều chỉnh khi đã thấy cách firmware thật báo trạng thái.
- OLED chưa có chức năng được xác nhận. Không mặc định nó chỉ để debug hoặc phải đồng bộ với dashboard.
- Chưa đưa số đo năng lượng giả thành số đo thật; phần này để bàn sau.
