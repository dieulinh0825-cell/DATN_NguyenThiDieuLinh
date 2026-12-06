# FloodWatch — V2 JSN-SR04T

ESP32 + NEO-6M + JSN-SR04T → Firebase Realtime Database → Flask + Leaflet; đồng thời broadcast ESP-NOW tới ESP8266.
JSN-SR04T dùng TRIG GPIO5, ECHO GPIO18, đầu dò cao 150 cm so với mặt đường. Mực nước = 150 cm − khoảng cách đo được; có lọc trung vị và báo số đo không hợp lệ. Xem [đấu dây, chia áp ECHO và nâng cấp V2](docs/JSN_SR04T.md). Web vẫn hỗ trợ trạm demo V1.

## Cấu trúc dự án

```text
Code/
├── Web/                         # Toàn bộ ứng dụng web
│   ├── app.py                   # Điểm chạy Flask, hỗ trợ IP LAN
│   ├── floodwatch/               # API, xử lý dữ liệu và Firebase
│   ├── templates/index.html     # Giao diện HTML
│   ├── static/
│   │   ├── app.css              # Style và responsive
│   │   ├── app.js               # Bản đồ, thiết bị, ngưỡng cảnh báo
│   │   └── vendor/leaflet/      # Leaflet cục bộ + giấy phép
│   ├── tests/                   # Kiểm thử web
│   ├── instance/demo.json       # Dữ liệu demo đã lưu (không commit)
│   ├── .env                     # Cấu hình riêng (không commit)
│   ├── .env.example             # Cấu hình mẫu
│   └── requirements*.txt        # Thư viện Python
├── firmware/ESP32_IOT_Tran/     # Sketch, cấu hình mẫu và TLS roots
├── firebase/                    # Seed và database rules
├── scripts/                     # Tiện ích cập nhật chứng chỉ
├── docs/SETUP.md                # Nối dây và cấu hình chi tiết
├── secrets/                     # Tự đặt service-account key tại đây
├── .venv/                       # Môi trường Python của dự án
├── platformio.ini               # Cấu hình build/nạp ESP32
├── pytest.ini                   # Cấu hình kiểm thử
└── app.py                       # Lệnh chạy cũ, chuyển tiếp sang Web/app.py
```

`.pio/`, `__pycache__/`, `.pytest_cache/` là thư mục do công cụ tạo. `.vscode/` chứa cấu hình IDE. `CLAUDE.md` và `promt.md` là tài liệu ban đầu.

## Chạy web

Tại thư mục gốc `E:\Work\Linh\Code`:

```powershell
.\.venv\Scripts\python.exe Web\app.py
```

Lệnh cũ `.\.venv\Scripts\python.exe app.py` vẫn chạy được. Hoặc từ trong `Web/`: `..\.venv\Scripts\python.exe app.py`.

- Trên máy này: **http://127.0.0.1:5000**.
- Trên điện thoại/máy khác cùng mạng: **http://<IPv4-của-máy-chạy-web>:5000**.
- Terminal Flask hiển thị địa chỉ LAN khi khởi động. Có thể xem IPv4 bằng `ipconfig`. IP có thể đổi khi chuyển mạng.

Web mặc định lắng nghe `0.0.0.0:5000`, debug tắt. Không nhập `0.0.0.0` trên điện thoại; nhập IPv4 của máy chủ. Nếu không vào được, kiểm tra cùng Wi-Fi/LAN, máy chủ còn chạy, mạng không bật client isolation, và Windows Firewall cho phép Python/cổng 5000 trên mạng Private. Không cần mở cổng trên router để dùng LAN.

Cổng và địa chỉ bind chỉnh trong `Web/.env`:

```dotenv
HOST=0.0.0.0
PORT=5000
MAP_DEFAULT_LAYER=google_street
```

Chỉ dùng trên máy hiện tại thì đổi `HOST=127.0.0.1`. Đây là máy chủ phát triển phục vụ demo LAN; triển khai công khai cần WSGI server, HTTPS và xác thực người xem phù hợp.

## Cài mới trên máy khác

Yêu cầu Python 3.10+. Tạo lại `.venv` khi chuyển máy:

```powershell
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r Web\requirements-dev.txt
Copy-Item Web\.env.example Web\.env
.\.venv\Scripts\python.exe Web\app.py
```

Không copy đè `Web/.env` nếu đã có cấu hình. File `.env` và dữ liệu demo của bản trước đã được chuyển vào `Web/`, giữ nguyên giá trị. Các khóa Google Maps API cũ không còn được dùng bởi bản đồ Leaflet.

## Dữ liệu và cấu hình thật

`DEMO_MODE=true` dùng `Web/instance/demo.json`; ngưỡng thay đổi chỉ lưu cục bộ. `DEMO_MODE=false` đọc Firebase thật và không tự chuyển sang dữ liệu mẫu khi lỗi. Bản đồ tải độc lập với Firebase, không yêu cầu nhập Google Maps JavaScript API key như phiên bản trước. Nền bản đồ vẫn cần Internet.

Xem [hướng dẫn cấu hình Firebase, ESP32 và bản đồ](docs/SETUP.md). Mã lưu ngưỡng là `ADMIN_TOKEN` trong `Web/.env`; credential tương đối tính từ gốc dự án, ví dụ `secrets/service-account.json`.

## Kiểm tra và build

Tại gốc dự án:

```powershell
.\.venv\Scripts\python.exe -m pytest -q
node --check Web\static\app.js
.\.venv\Scripts\python.exe -m unittest discover -s Web/tests -p "test_*.py"
.\.venv\Scripts\python.exe Web\tests\map_browser_test.py
pio run
```

Firmware nằm tại `firmware/ESP32_IOT_Tran/`; phần đọc JSN-SR04T ở `jsn_sr04t_water.h`. Backend trong `Web/floodwatch/` hỗ trợ cả số đo cảm biến và trạm demo cũ.

Kiểm thử bản đồ `map_browser_test.py` dùng Chromium và Leaflet thật với dữ liệu trạm giả lập, không kết nối Firebase. Trước lần chạy đầu, cài bằng `.\.venv\Scripts\python.exe -m pip install playwright` và `.\.venv\Scripts\python.exe -m playwright install chromium`. Kiểm tra chọn trạm đưa bản đồ về đúng tọa độ, cập nhật định kỳ không tự đổi khung nhìn, biểu tượng bám đúng GPS, giữ dữ liệu khi mất kết nối và phục hồi khi đọc lại thành công. `test_data_reads.py` kiểm tra thử lại có giới hạn, xử lý lỗi nguồn và dữ liệu sai cấu trúc.

Đã xác minh sau khi sắp xếp: 28 tests Python, 3 tests hành vi bản đồ với DOM/Leaflet giả lập, build ESP32 thành công; HTTP qua localhost và IP LAN trên máy chủ trả 200; bốn nguồn tile đều trả ảnh cho yêu cầu thử. Chưa kiểm tra trực quan trong trình duyệt, truy cập từ điện thoại hoặc dữ liệu Firebase/phần cứng thật.

## ESP-NOW broadcast

ESP32 phát mực nước JSN-SR04T mỗi 500 ms; ESP8266 tự dò kênh và nhận khi vào vùng phủ sóng, phân biệt số đo hợp lệ và lỗi cảm biến. Xem [hướng dẫn ESP-NOW, build/nạp ESP8266 và kiểm tra phần cứng](docs/ESP_NOW.md).
