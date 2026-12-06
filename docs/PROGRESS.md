# Tiến độ Smart Home IoT

- **Phase 0 · Bước 0.3 — Android/LAN PASS, chờ xác minh ThingsBoard.** Bước 0.1 và 0.2 đã đạt. Phase 1–8 chưa bắt đầu.
- **Roadmap chính** [SMART_HOME_IOT_IMPLEMENTATION_PLAN.md](../SMART_HOME_IOT_IMPLEMENTATION_PLAN.md), mục 7. Kế hoạch và tiêu chí của Phase 0 nằm trong `.agent/plan.md` và `.agent/checks.md`.

## Môi trường

- `[verified: uname -srmo và lệnh --version]` Linux x86_64, Git 2.53.0, PlatformIO Core 6.2.0, Arduino CLI 1.5.1.
- `[verified: gh repo view, git fetch và git status --short --branch]` Repo GitHub public. Nhánh `main` cục bộ theo dõi `origin/main`; dùng repo này cho các mốc đã nghiệm thu theo yêu cầu của người dùng. [Repo GitHub](https://github.com/zronin-189/IoT_Smart_Home)
- `[verified: xác nhận của người dùng và kiểm tra host]` Bo ESP32-S3 N16R8 cắm cổng COM. Host thấy bộ chuyển `1a86:55d3` ở `/dev/ttyACM0` qua `cdc_acm` và có quyền đọc/ghi.
- `[verified: datasheet Espressif và manifest/SDK cài trên máy]` N16R8 có flash 16 MB Quad SPI và PSRAM 8 MB Octal SPI theo đặc tả. Dùng profile ESP32-S3 cơ sở `esp32-s3-devkitc-1` với thiết lập N16R8 và Arduino UART. `[unverified]` Revision PCB và bộ nhớ đo trực tiếp trên bo. [Datasheet](https://documentation.espressif.com/api/resource/doc/file/3yD6w5Y5/FILE/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf#page=3)
- `[verified: adb -d shell]` Điện thoại Vsmart Live 4, Android 11 (API 30), Termux 0.118.3. Đã kiểm tra kết nối từ Android tới máy tính qua Wi-Fi LAN.
- `[unverified]` Instance ThingsBoard, quyền truy cập và MQTT endpoint còn `TBD`.

## Lần cập nhật 06/12/2026

- Bước 0.1 PASS: xác định bo N16R8, đường COM và cấu hình PlatformIO theo đặc tả.
- Bước 0.2 PASS: khởi tạo Git cục bộ và tạo README, bản roadmap, MQTT v1, cấu hình PlatformIO, mẫu Wi-Fi/MQTT và `.gitignore`. Đã kiểm tra `cmp`, các liên kết, JSON mẫu, `pio project config --lint` và `git check-ignore`.
- Bước 0.3: dùng `adb -d shell` và `toybox nc` gửi HTTP qua `wlan0`; máy tính nhận yêu cầu từ IP Wi-Fi của điện thoại, trả `200 OK` và `SMART_HOME_LAN_OK`. Trình nghe thử đã đóng. Termux đã có sẵn; gateway sẽ được cấu hình ở Phase 1.
- Build firmware, flash và đọc log serial trên bo: `NOT RUN`.
- Tiếp theo: xác nhận instance ThingsBoard truy cập được để nghiệm thu bước 0.3, rồi build firmware kiểm tra ở bước 0.4.
