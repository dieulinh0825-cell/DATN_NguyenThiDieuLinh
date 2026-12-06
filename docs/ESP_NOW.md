# ESP-NOW: ESP32 phát mực nước, ESP8266 nhận khi ở trong vùng phủ sóng

## Hoạt động

- ESP32 phát broadcast không mã hóa tới `FF:FF:FF:FF:FF:FF`, chu kỳ 500 ms. Không cần biết MAC máy nhận, ghép đôi hay mật khẩu.
- V2 phát **mực nước đo bằng JSN-SR04T**: 150 cm trừ khoảng cách đã lọc. TRIG GPIO5, ECHO GPIO18. Xem [hướng dẫn cảm biến và đấu dây](JSN_SR04T.md). Khi mẫu lỗi hoặc quá cũ, phát cờ không hợp lệ và mực nước -1; ESP8266 in `SENSOR INVALID` thay vì giá trị số.
- Task phát riêng tiếp tục chạy khi vòng lặp chính chờ HTTPS/NTP/Firebase. ESP-NOW dùng kênh radio hiện tại của ESP32; khi nối router, đó là kênh Wi-Fi của router. Lúc Wi-Fi quét/kết nối lại, có thể mất gói tạm thời.
- ESP8266 không cần Wi-Fi/Internet. Máy nhận dò kênh 1–13, dừng 700 ms mỗi kênh; khi nhận gói FloodWatch hợp lệ thì giữ kênh đó và in mực nước cùng MAC nguồn, số thứ tự trên Serial 115200 baud.
- Không nhận gói hợp lệ trong 3 giây: báo dữ liệu cũ và dò lại. Một vòng dò mất khoảng 9.1 giây; phát hiện có thể lâu hơn nếu mất gói. Khi đã khóa kênh, nhận được các trạm cùng kênh; không theo dõi đồng thời trạm ở nhiều kênh.
- “Đến gần” nghĩa là đi vào vùng phủ sóng radio, không phải đo khoảng cách hay kích hoạt theo số mét cụ thể. Broadcast không có xác nhận nhận được từ từng thiết bị.

Thiết bị ESP-NOW khác có thể nhận broadcast nếu đang nghe cùng kênh và có firmware nhận ESP-NOW phù hợp. Để đọc thông tin mực nước, cần giải mã đúng cấu trúc bên dưới. Gói mở không xác thực người gửi; magic/version chỉ nhận diện định dạng.

## Build và nạp

ESP32 giữ nguyên `platformio.ini` và các lệnh hiện có:

```powershell
pio run -e esp32dev
pio run -e esp32dev --target upload
pio device monitor --baud 115200
```

ESP8266 dùng cấu hình bổ sung, mặc định NodeMCU 1.0 / ESP-12E (`nodemcuv2`):

```powershell
pio run -c platformio-esp8266.ini -e esp8266
pio run -c platformio-esp8266.ini -e esp8266 --target upload --upload-port COM7
pio device monitor --port COM7 --baud 115200
```

Thay `COM7` bằng cổng máy nhận. Nếu board ESP8266 khác, chỉnh `board` trong `platformio-esp8266.ini`. Lần build đầu cần tải platform/toolchain ESP8266. Chỉ cần cấp nguồn cho ESP8266; chưa thêm màn hình, LED hay còi.

Mỗi thư mục sketch có sẵn `espnow_water_packet.h` và include bằng tên file, không dùng đường dẫn `../common/`. Khi dùng Arduino IDE, mở file `.ino` và giữ các file `.h` cùng thư mục với nó. Phiên bản được dùng là Arduino-ESP32 2.x qua `espressif32@6.10.0` và Arduino-ESP8266 qua `espressif8266@4.2.1`.

Callback gửi ESP32 tự chọn chữ ký theo `ESP_IDF_VERSION`: trước 5.5 dùng `const uint8_t *`; từ 5.5 dùng `const esp_now_send_info_t *` (bí danh của `wifi_tx_info_t`). Phần tương thích này hỗ trợ thay đổi API callback trong Arduino-ESP32 mới; chưa build lại hoặc xác minh toàn bộ sketch trên phiên bản board package bạn đang dùng.

## Định dạng gói v1

Header chuẩn dùng chung: `firmware/common/espnow_water_packet.h`; hai bản giống hệt được đặt trong `firmware/ESP32_IOT_Tran/` và `firmware/ESP8266_IOT_REV/` để mỗi sketch dùng độc lập trong Arduino IDE. Khi đổi định dạng gói, cập nhật đồng bộ cả ba file. Tổng 20 byte, số nhiều byte theo little-endian, không padding.

| Offset | Kiểu / độ dài | Nội dung |
| --- | --- | --- |
| 0 | 4 byte | ASCII `FWLV` |
| 4 | uint8 | Version = 1 |
| 5 | uint8 | Flags: bit 0 = DEMO; bit 1 = số đo không hợp lệ; các bit khác = 0 |
| 6 | uint16 | Reserved = 0 |
| 8 | int32 | Mực nước, đơn vị mm; -1 khi không hợp lệ |
| 12 | uint32 | Số thứ tự lần thử gửi, tăng dần và quay vòng; về 0 khi khởi động lại |
| 16 | uint32 | `millis()` của ESP32, không phải thời gian UTC |

MAC nguồn lấy từ callback nhận ESP-NOW, không cần đưa vào payload. Máy nhận bỏ qua gói sai độ dài, magic, version, reserved hoặc flags. Callback chỉ lưu gói mới nhất; Serial được xử lý trong `loop()`. Đây là bộ nhận trạng thái hiện tại, không phải bộ lưu mọi gói khi có nhiều trạm phát cùng lúc.

Nạp lại ESP8266 khi nâng cấp V2 để hiểu bit báo lỗi cảm biến. Gói đo hợp lệ giữ version = 1, flags = 0 và cùng cấu trúc 20 byte. Máy nhận V1 cũ bỏ qua gói có bit báo lỗi mới, dẫn đến báo mất tín hiệu sau timeout; máy nhận mới phân biệt lỗi cảm biến với mất liên lạc.

## Kiểm tra trên phần cứng

1. Nạp cả hai board, mở Serial 115200. ESP32 phải báo `Open broadcast every 500 ms`; ESP8266 báo `Found station on channel ...`, sau đó mực nước và `SENSOR` với số thứ tự tăng dần. Khi đầu dò cách bề mặt 120 cm, mực nước dự kiến khoảng 30 cm; ngắt ECHO phải báo `SENSOR INVALID`.
2. Kiểm tra ESP32 vẫn đọc GPS và upload Firebase như trước trong khi ESP8266 tiếp tục nhận.
3. Tắt ESP32 hoặc đưa ESP8266 ra ngoài vùng phủ sóng: sau khoảng 3 giây máy nhận báo `Signal lost; water data is stale`. Bật lại/đưa đến gần: máy nhận tự tìm lại.
4. Thử router kênh 1, 6, 11 (và 12/13 nếu dùng): sau khi ESP32 kết nối lại, ESP8266 phải tự dò đến kênh mới. Thử tắt Internet nhưng giữ router để kiểm tra việc nhận không phụ thuộc Firebase.
5. Thử thêm máy nhận cùng firmware: các máy đều nhận được, không cần thêm MAC vào ESP32.

Build thành công chỉ kiểm tra biên dịch; cần thực hiện các bước trên với board thật để xác minh phạm vi, mất gói và hoạt động đồng thời Wi-Fi/ESP-NOW.

Tài liệu: [ESP-NOW của Espressif](https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32/api-reference/network/esp_now.html), [API ESP-NOW trong Arduino ESP8266](https://github.com/esp8266/Arduino/blob/master/tools/sdk/include/espnow.h).
