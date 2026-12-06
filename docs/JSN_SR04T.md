# FloodWatch V2 — JSN-SR04T

## Đấu dây

Dùng ESP32 DevKit/WROOM và JSN-SR04T ở chế độ **TRIG/ECHO**. Các biến thể UART tự phát dữ liệu cần chuyển về chế độ TRIG/ECHO theo tài liệu đúng phiên bản module.

| JSN-SR04T | Nối tới |
| --- | --- |
| VCC | Nguồn 5 V ổn định |
| GND | GND chung với ESP32 |
| TRIG | GPIO4 |
| ECHO | GPIO18 qua mạch hạ mức tín hiệu nếu ECHO là 5 V |

Không nối ECHO 5 V trực tiếp vào GPIO18. Ví dụ chia áp cho tín hiệu 5 V:

```text
ECHO ---- 10 kΩ ----+---- GPIO18
                   |
                  20 kΩ
                   |
                  GND
```

Điện áp tại GPIO18 khoảng 3.33 V với đầu vào 5 V. Đây là số GPIO, không phải số thứ tự chân trên hàng chân board. Giữ nguyên dây GPS GPIO16/17.

## Lắp đặt và công thức

Đặt **mặt đầu dò** cao 150 cm so với mặt đường khô, hướng thẳng xuống. Độ cao trong code ở `kMountHeightMm = 1500`, file `firmware/ESP32_IOT_Tran/jsn_sr04t_water.h`.

```text
mực nước (cm) = max(0, 150 - khoảng cách đo được (cm))
```

| Khoảng cách đầu dò → bề mặt | Mực nước |
| --- | --- |
| 150 cm | 0 cm |
| 140 cm | 10 cm |
| 120 cm | 30 cm |
| 100 cm | 50 cm |
| 25 cm | 125 cm |

Code chọn vùng đo gần tối thiểu **25 cm** để phù hợp cả các phiên bản JSN-SR04T có vùng mù 25 cm. Không dùng số đo trong vùng mù để suy ra mực nước; cấu hình này chỉ tính mực nước khoảng **0–125 cm**. Nước cao hơn không thể đo tin cậy bằng cấu hình lắp đặt này. Số đo 150–155 cm được chấp nhận với mực nước 0 cm để dung sai mặt đường; xa hơn 155 cm bị coi là không hợp lệ. Cần hiệu chuẩn độ cao theo khoảng cách thực tế khi mặt đường khô, thay vì tăng dung sai để che lỗi lắp đặt.

Đầu dò phải nhìn thấy vùng bề mặt thoáng; xe, người hoặc vật cản dưới đầu dò cũng tạo echo và có thể bị hiểu là nước. Mặt nước nghiêng, sóng, bọt và nhiệt độ có thể ảnh hưởng số đo. Công thức thời gian echo dùng hệ số danh định `distance_cm = echo_us / 58`, chưa bù nhiệt độ.

## Xử lý và gửi dữ liệu

- Task cảm biến chạy riêng với GPS và HTTPS. Chờ khởi động 300 ms, xung TRIG 20 µs, timeout ECHO 40 ms; nghỉ 100 ms sau mỗi lần đo. Nếu ECHO còn HIGH trước khi kích thì bỏ lượt đó, không kích chồng.
- Bắt hai cạnh ECHO bằng ngắt GPIO, bật thu trước khi kích TRIG. Task nhường CPU trong lúc chờ; độ rộng xung được tính từ thời điểm hai cạnh, không phụ thuộc khoảng nghỉ của task. Đây là cách giảm nguy cơ bỏ lỡ xung khi task bị tạm dừng; vẫn cần kiểm chứng trên phần cứng.
- Mỗi nhóm 5 lần đo cần ít nhất 3 lần hợp lệ. Lấy trung vị các số đo hợp lệ, công bố khoảng mỗi 0.5–0.7 giây nếu task được chạy bình thường. Tuổi mẫu tính từ lần đo hợp lệ cuối nhóm. Log cảm biến khoảng 2 giây/lần.
- Nhóm đo không đạt hoặc mẫu quá 2 giây: đánh dấu không hợp lệ. Không biến timeout thành 150 cm nước hoặc 0 cm nước.
- ESP-NOW vẫn broadcast mỗi 500 ms, mực nước theo mm. Số đo thật có flags = 0; mẫu lỗi có flags = 2 và mực nước = -1. ESP8266 mới in `SENSOR` hoặc `SENSOR INVALID`, vẫn giữ kênh khi nhận được gói báo lỗi cảm biến.
- Firebase giữ chu kỳ upload cũ, sử dụng cùng nguồn số đo với ESP-NOW. Dữ liệu gửi có nguồn và cờ hợp lệ; mẫu lỗi gửi các trường số đo bằng `null` (Firebase xóa các trường đó).

### Đọc log chẩn đoán

Mỗi dòng log cho biết kết quả **nhóm 5 lượt gần nhất**, không phải toàn bộ các lượt trong 2 giây:

```text
[JSN-SR04T] Distance: 51.9 cm | Water: 98.1 cm | valid=5/5 no_rise=0 no_fall=0 busy=0 near=0 far=0 last_echo=51.9 cm
```

- `valid`: số lượt trong khoảng 25–155 cm. Dưới 3/5 thì nhóm không hợp lệ; không giữ số đo nhóm trước để che mất tín hiệu.
- `no_rise`: không bắt được cạnh lên ECHO trong 40 ms. Kiểm tra nguồn, GND chung, TRIG/ECHO, chế độ module và bề mặt phản xạ.
- `no_fall`: đã thấy cạnh lên nhưng không có xung hoàn tất trong cửa sổ 40 ms.
- `busy`: ECHO đã HIGH trước khi kích; có thể xung trước chưa kết thúc hoặc chân bị giữ HIGH.
- `near` / `far`: đã nhận xung nhưng tính ra khoảng cách dưới 25 cm / trên 155 cm. `far` có thể là phản xạ ngoài phạm vi lắp đặt hoặc xung báo không có vật của module, không nhất thiết là vật thật ở khoảng cách đó.
- `last_echo`: khoảng cách quy đổi từ xung hoàn tất cuối nhóm, kể cả xung bị loại vì quá gần/xa; chỉ dùng chẩn đoán, không phải số đo trung vị được gửi đi. `none` nghĩa là không nhận được xung hoàn tất trong nhóm.

Ví dụ 51.9 cm → 98.1 cm là đúng công thức. Nếu ngay sau đó báo không hợp lệ, các bộ đếm mới giúp phân biệt lỗi không có xung và xung nằm ngoài vùng đo; chỉ hai dòng log cũ chưa đủ kết luận lỗi phần mềm hay đấu dây/cảm biến.

Schema bổ sung:

```text
devices/{uid}/config/water_sensor          = "jsn_sr04t"
devices/{uid}/config/sensor_height_cm      = 150
devices/{uid}/telemetry/water_source      = "jsn_sr04t"
devices/{uid}/telemetry/water_valid       = true hoặc false
devices/{uid}/telemetry/water_level_cm    = mực nước, hoặc null khi lỗi
devices/{uid}/telemetry/distance_cm       = khoảng cách, hoặc null khi lỗi
devices/{uid}/telemetry/water_sample_age_ms = tuổi mẫu khi tạo bản tin
```

Web ưu tiên số đo cảm biến, hiển thị nguồn JSN-SR04T, khoảng cách và độ cao lắp đặt. Mẫu bị đánh dấu lỗi, tuổi mẫu từ 2 giây trở lên lúc tạo bản tin, hoặc trạm quá 60 giây không cập nhật sẽ hiển thị mực nước “—”. Nếu web mất kết nối nguồn, giữ bản dữ liệu gần nhất kèm cảnh báo chưa có số đo mới. Trạm V1 vẫn đọc `static_water_level_cm` và ghi rõ mô phỏng; không dùng trường này thay cho một số đo cảm biến lỗi.

## Nâng cấp và kiểm tra

1. Kiểm tra điện áp ECHO và đấu dây trước khi cấp nguồn.
2. Nạp sketch ESP32 mới, giữ tất cả header trong thư mục sketch. Không cần cài thư viện JSN-SR04T riêng; code sử dụng API Arduino.
3. Nạp lại ESP8266 để hiểu cờ báo số đo không hợp lệ. Bản ESP8266 cũ vẫn nhận số đo hợp lệ nhưng bỏ qua gói có cờ lỗi mới, sau đó sẽ báo mất tín hiệu.
4. Khởi động lại `app.py`, Ctrl + F5 trên web. Dùng `DEMO_MODE=false` để xem Firebase thật.
5. Đặt mặt phẳng đủ lớn cách đầu dò 150/120/100 cm, đối chiếu lần lượt gần 0/30/50 cm trên Serial, ESP8266 và web. Sai số phải được đánh giá trên phần cứng thực tế.
6. Ngắt ECHO hoặc rút cảm biến: sau một nhóm đo, ESP8266 phải báo `SENSOR INVALID`; sau chu kỳ upload, web hiện “—”, không quay về 15 cm hoặc báo 0 cm. Cắm lại để kiểm tra phục hồi.
7. Kiểm tra GPS, Firebase và thao tác bản đồ vẫn hoạt động trong lúc cảm biến đo.

Phiên bản này chưa được build/nạp hoặc xác minh trên phần cứng trong phiên cập nhật, theo yêu cầu người dùng tự build. Kiểm thử backend/giao diện chỉ xác minh xử lý và hiển thị dữ liệu.

Tài liệu tham khảo: [hướng dẫn JSN-SR04T](https://www.openbikesensor.org/docs/other/collective-order/jsn-sr04t-en.pdf), [datasheet ESP32](https://www.espressif.com/sites/default/files/documentation/esp32_datasheet_en.pdf), [mã nguồn pulseIn của Arduino-ESP32 2.0.17](https://github.com/espressif/arduino-esp32/blob/2.0.17/cores/esp32/wiring_pulse.c) (chờ xung đang HIGH kết thúc trước khi bắt xung kế tiếp).
