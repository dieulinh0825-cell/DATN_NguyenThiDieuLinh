# Cấu hình Firebase và ESP32

## Firebase Realtime Database

1. Tạo project và Realtime Database. Lấy chính xác URL database, không thêm `/` ở cuối.
2. Bật Authentication → Email/Password. Tạo tài khoản riêng cho ESP32 và ghi lại UID.
3. Thay `REPLACE_WITH_FIREBASE_AUTH_UID` trong `firebase/seed.json` bằng UID trên. Chỉnh tên và `static_water_level_cm`. Import vào database mới/rỗng. Nếu database đã có dữ liệu, chỉ thêm các node cần thiết để tránh ghi đè khi import root.
4. Đưa `firebase/database.rules.json` lên tab Rules. ESP32 chỉ ghi telemetry của chính UID đã có config. Web đọc và ghi ngưỡng bằng Firebase Admin SDK.
5. Tải service-account key của project, lưu vào `secrets/service-account.json` tại thư mục gốc dự án.
6. Sửa `Web/.env`:

```dotenv
DEMO_MODE=false
FIREBASE_DATABASE_URL=https://YOUR_PROJECT-default-rtdb.asia-southeast1.firebasedatabase.app
GOOGLE_APPLICATION_CREDENTIALS=secrets/service-account.json
ADMIN_TOKEN=YOUR_RANDOM_ADMIN_TOKEN
HOST=0.0.0.0
PORT=5000
MAP_DEFAULT_LAYER=google_street
```

Đường dẫn credential tương đối được tính từ **gốc dự án**, dù chạy lệnh tại `Web/` hay thư mục khác. Giữ service-account key và `.env` riêng khi chia sẻ mã nguồn. Khởi động lại web sau khi sửa `.env`.

Tạo mã quản trị từ thư mục gốc:

```powershell
.\.venv\Scripts\python.exe -c "import secrets; print(secrets.token_urlsafe(32))"
```

Dán mã vào `ADMIN_TOKEN`, nhập cùng mã khi lưu ngưỡng trên web. Bản đã chuẩn bị có mã ngẫu nhiên tại `Web/.env`; không cần thay nếu đang sử dụng.

## Bản đồ

Leaflet 1.9.4 nằm tại `Web/static/vendor/leaflet/`, cùng giấy phép BSD. Bản đồ khởi tạo độc lập với dữ liệu Firebase. Có bốn lớp: Google Maps, vệ tinh Hybrid, CartoDB Voyager và OpenStreetMap. `MAP_DEFAULT_LAYER` nhận `google_street`, `google_sat`, `carto` hoặc `osm`.

Lớp Google sử dụng URL tile giống dự án mẫu `E:\Work\Long\code`; đây không phải tích hợp Google Maps JavaScript API trước đây. `GOOGLE_MAPS_API_KEY` và `GOOGLE_MAPS_MAP_ID` cũ không còn được dùng. Nền bản đồ cần Internet; file Leaflet được máy chủ phục vụ cục bộ. Khi nguồn tile lỗi, giao diện báo lỗi và cho chọn nguồn khác. Khả năng truy cập các URL tile phụ thuộc nhà cung cấp; cách này không thay thế cấu hình dịch vụ bản đồ chính thức khi triển khai sản phẩm.

Chọn thiết bị hoặc bấm biểu tượng trạm để đưa bản đồ đến đúng tọa độ trạm và mở popup mực nước. Bản đồ nhảy trực tiếp, phóng tới mức zoom tối thiểu 16 và giữ mức zoom nếu đang xem gần hơn; thao tác chỉ đổi khung nhìn, không sửa tọa độ GPS. Cập nhật dữ liệu định kỳ không tự kéo bản đồ. Trạm chưa có tọa độ chỉ hiện chi tiết, không đổi khung nhìn. Bấm “Tất cả trạm” khi muốn đưa các trạm vào khung nhìn. Marker mờ biểu thị chưa có GPS mới; không tạo tọa độ giả cho thiết bị thật. Vị trí mẫu TP.HCM chỉ có trong chế độ demo.

## Nối và nạp ESP32

Cấu hình mặc định: ESP32 DevKit/WROOM, NEO-6M, UART2 9600 baud.

| NEO-6M | ESP32 |
| --- | --- |
| TX | GPIO16 (RX2) |
| RX | GPIO17 (TX2), tùy chọn |
| GND | GND |
| VCC | Theo điện áp của breakout; mức tín hiệu UART ESP32 là 3.3 V |

Đặt anten ở nơi thoáng để bắt GPS. V2 đọc JSN-SR04T: TRIG GPIO5, ECHO GPIO18, đầu dò cao 150 cm so với mặt đường. Xem [đấu dây, chia áp ECHO và hiệu chuẩn](JSN_SR04T.md). Nếu dùng board S3/C3, cần đổi board, UART và chân cho phù hợp.

1. Copy `firmware/ESP32_IOT_Tran/config.example.h` thành `floodwatch_config.h` cùng thư mục.
2. Điền Wi-Fi 2.4 GHz, Firebase Web API key, database URL, email/password thiết bị và UID vào `DEVICE_ID`.
3. Tại gốc dự án:

```powershell
pio run
pio run --target upload
pio device monitor --baud 115200
```

Hoặc mở `firmware/ESP32_IOT_Tran/ESP32_IOT_Tran.ino` trong Arduino IDE, chọn ESP32 Dev Module, cài TinyGPSPlus 1.1.0 và ArduinoJson 7.4.2 rồi Verify/Upload.

Firmware đọc GPS trên task riêng, đồng bộ NTP trước khi xác thực HTTPS, đăng nhập lại trước khi token hết hạn. GPS cũ quá 5 giây được đánh dấu không hợp lệ. PATCH giữ vị trí gần nhất khi mất GPS. Bản tin được gửi khoảng 5 giây cộng thời gian HTTP; lỗi thử lại sau 30 giây. `updated_at` và `fix_at` dùng timestamp Firebase; `fix_at` là lúc nhận bản tin GPS còn mới.

Cập nhật trust anchors công khai của Google:

```powershell
.\.venv\Scripts\python.exe scripts/update_google_roots.py
```

## Schema và kiểm thử đầu cuối

```text
settings/thresholds/{watch_cm, warning_cm, danger_cm}
devices/{firebase_auth_uid}/config/{name, static_water_level_cm}
devices/{firebase_auth_uid}/config/{water_sensor, sensor_height_cm}
devices/{firebase_auth_uid}/telemetry/{lat, lng, gps_valid, satellites, updated_at, fix_at}
devices/{firebase_auth_uid}/telemetry/{water_source, water_valid, water_level_cm, distance_cm, water_sample_age_ms}
```

Web đọc snapshot sau mỗi 5 giây kể từ lần đọc trước hoàn tất. Quá 60 giây không có bản tin: ngoại tuyến. Ngưỡng mặc định: 10/20/40 cm, dùng chung các trạm. Trạm V2 dùng mực nước JSN-SR04T; `static_water_level_cm` chỉ phục vụ trạm demo cũ. Mẫu cảm biến lỗi/cũ hiển thị “—”, không dùng lại giá trị demo.

Khi đọc Firebase qua REST không xác thực, backend thử lại một lần nếu gặp timeout, lỗi kết nối tạm thời hoặc HTTP 408/429/500/502/503/504; mỗi lần đọc dùng timeout 10 giây. Nhánh Firebase Admin SDK dùng cơ chế thử lại sẵn có của SDK. Trình duyệt chờ tối đa 30 giây và gộp các yêu cầu tải dữ liệu trùng thời điểm. Nếu vẫn lỗi, giữ bản dữ liệu gần nhất kèm cảnh báo, rồi tiếp tục thử ở chu kỳ sau; không chuyển sang dữ liệu demo. Dữ liệu nguồn sai cấu trúc cũng được báo lỗi, không thay thế bản dữ liệu hợp lệ trước đó.

Terminal ghi loại lỗi như `TimeoutError` và mã HTTP để chẩn đoán, không ghi khóa hoặc toàn bộ URL. Nếu gặp 401/403, kiểm tra tệp `GOOGLE_APPLICATION_CREDENTIALS` và database rules; tệp khóa không tồn tại thì code hiện dùng nhánh REST không xác thực, nên chỉ đọc được khi rules cho phép. Sau khi sửa backend, khởi động lại `app.py` và tải lại trang.

Sau khi cấu hình, kiểm tra Serial có `Firebase authenticated`, `Telemetry HTTP 200`, GPS valid; đối chiếu tọa độ Firebase/web; rút nguồn để thử ngoại tuyến; đổi ngưỡng và tải lại trang để kiểm tra lưu bền vững. Rules cần kiểm chứng trên emulator hoặc project thử trước triển khai thật.

Tài liệu: [Firebase REST Auth](https://firebase.google.com/docs/reference/rest/auth), [Leaflet](https://leafletjs.com/), [ESP32 UART](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/serial.html), [Google Trust Services](https://pki.goog/repository/).
