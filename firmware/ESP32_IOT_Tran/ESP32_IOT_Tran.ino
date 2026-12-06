#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <TinyGPSPlus.h>
#include <time.h>
#if __has_include("floodwatch_config.h")
#include "floodwatch_config.h"
#elif __has_include("config.h")
#include "config.h"
#elif __has_include("config.example.h")
#include "config.example.h"
#else
#error "Chưa tìm thấy file cấu hình! Vui lòng tạo floodwatch_config.h hoặc config.h."
#endif
#include "google_roots.h"
#include "jsn_sr04t_water.h"
#include "espnow_water_sender.h"
#include "oled_display.h"

HardwareSerial gpsSerial(2);
TinyGPSPlus gps;
portMUX_TYPE gpsMutex = portMUX_INITIALIZER_UNLOCKED;

struct GpsSample {
  double lat = 0;
  double lng = 0;
  uint32_t satellites = 0;
  uint32_t capturedAt = 0;
  bool valid = false;
} latest;

// Kết nối TLS bền vững (HTTP Keep-Alive) giúp giảm thời gian gửi Firebase từ ~2.5s xuống ~100ms
WiFiClientSecure firebaseClient;
HTTPClient firebaseHttp;
String currentFirebaseUrl = "";

String idToken = "";
String deviceUid = "";
uint32_t signedInAt = 0;
uint32_t tokenLifetimeMs = 0;
uint32_t lastAttempt = 0;
uint32_t lastWifiAttempt = 0;
uint32_t lastNtpLog = 0;
uint32_t retryInterval = 0;
bool configured = false;
bool wifiWasConnected = false;
bool ntpSynced = false;
bool configUploaded = false;

void closeFirebaseConnection() {
  firebaseHttp.end();
  firebaseClient.stop();
  currentFirebaseUrl = "";
}

// Task đọc dữ liệu từ module GPS độc lập với tác vụ mạng
void gpsTask(void *parameter) {
  uint32_t lastDiagnostics = 0;
  for (;;) {
    while (gpsSerial.available()) {
      gps.encode(gpsSerial.read());
    }

    const uint32_t nowMs = millis();
    const uint32_t ageMs = gps.location.age();
    GpsSample sample;
    sample.valid = gps.location.isValid() && ageMs < 5000;
    if (sample.valid) {
      sample.lat = gps.location.lat();
      sample.lng = gps.location.lng();
      sample.capturedAt = nowMs >= ageMs ? (nowMs - ageMs) : 0;
    }
    sample.satellites = (gps.satellites.isValid() && gps.satellites.age() < 5000)
      ? gps.satellites.value()
      : 0;

    portENTER_CRITICAL(&gpsMutex);
    latest = sample;
    portEXIT_CRITICAL(&gpsMutex);
    FloodWatchOled::updateGps(sample.lat, sample.lng, sample.satellites, sample.valid);

    // Chẩn đoán trạng thái GPS mỗi 5 giây
    if (nowMs - lastDiagnostics >= 5000) {
      lastDiagnostics = nowMs;
      if (gps.charsProcessed() == 0) {
        Serial.println("[GPS Cảnh báo] Chưa nhận được byte nào từ GPS! Kiểm tra dây: NEO-6M TX -> ESP32 GPIO 16, VCC 5V, GND.");
      } else if (sample.valid) {
        Serial.printf("[GPS] Tọa độ: %.6f, %.6f | Vệ tinh: %u\n", sample.lat, sample.lng, sample.satellites);
      } else {
        Serial.printf("[GPS] Đang chờ 3D fix | Vệ tinh: %u | Đã đọc: %lu bytes NMEA\n", sample.satellites, gps.charsProcessed());
      }
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

int requestAuthJson(const String &url, const String &payload, String &response) {
  WiFiClientSecure authClient;
  authClient.setCACert(GOOGLE_ROOTS_PEM);
  authClient.setHandshakeTimeout(8);
  HTTPClient http;
  http.setConnectTimeout(6000);
  http.setTimeout(6000);
  if (!http.begin(authClient, url)) return -1;
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(payload);
  response = code > 0 ? http.getString() : "";
  http.end();
  return code;
}

int patchFirebaseJson(const String &url, const String &payload) {
  firebaseHttp.useHTTP10(false);
  firebaseHttp.setReuse(true);
  firebaseHttp.setConnectTimeout(5000);
  firebaseHttp.setTimeout(5000);
  if (!firebaseHttp.begin(firebaseClient, url)) {
    closeFirebaseConnection();
    return -1;
  }
  firebaseHttp.addHeader("Content-Type", "application/json");
  int code = firebaseHttp.sendRequest("PATCH", payload);
  if (code > 0 && code != HTTP_CODE_NO_CONTENT) {
    firebaseHttp.getString(); // Đọc sạch body có Content-Length để tái sử dụng kết nối TLS
  }
  // Khi setReuse(true), end() chỉ xóa state HTTP (headers/buffer) nhưng VẪN GIỮ kết nối TLS mở
  firebaseHttp.end();
  if (code != 200 && code != 204) {
    closeFirebaseConnection();
  }
  return code;
}

bool signIn() {
  closeFirebaseConnection();

  JsonDocument body;
  body["email"] = DEVICE_EMAIL;
  body["password"] = DEVICE_PASSWORD;
  body["returnSecureToken"] = true;
  String payload, response;
  serializeJson(body, payload);

  int code = requestAuthJson(
    String("https://identitytoolkit.googleapis.com/v1/accounts:signInWithPassword?key=") + FIREBASE_API_KEY,
    payload,
    response
  );
  if (code != 200) {
    Serial.printf("[Auth] Đăng nhập Firebase thất bại (HTTP %d). Kiểm tra Email/Password và API Key.\n", code);
    return false;
  }

  JsonDocument result;
  if (deserializeJson(result, response)) {
    Serial.println("[Auth] Lỗi đọc phản hồi đăng nhập từ Firebase.");
    return false;
  }

  // Tự động nhận diện UID thiết bị từ Firebase Authentication, không cần nhập thủ công
  idToken = result["idToken"].as<String>();
  deviceUid = result["localId"].as<String>();
  uint32_t expires = result["expiresIn"].as<uint32_t>();

  if (idToken.isEmpty() || deviceUid.isEmpty() || expires < 120) {
    idToken = "";
    deviceUid = "";
    return false;
  }

  tokenLifetimeMs = (expires - 60) * 1000UL;
  signedInAt = millis();
  configUploaded = false;
  Serial.printf("[Auth] Đăng nhập Firebase thành công! UID thiết bị: %s\n", deviceUid.c_str());
  return true;
}

bool uploadTelemetry() {
  if (deviceUid.isEmpty() || idToken.isEmpty()) return false;

  GpsSample sample;
  portENTER_CRITICAL(&gpsMutex);
  sample = latest;
  portEXIT_CRITICAL(&gpsMutex);
  const uint32_t nowMs = millis();
  const bool valid = sample.valid && (nowMs >= sample.capturedAt) && (nowMs - sample.capturedAt < 3000);

  // Chuẩn hóa URL gốc Firebase
  String baseUrl = FIREBASE_DATABASE_URL;
  while (baseUrl.endsWith("/")) baseUrl.remove(baseUrl.length() - 1);

  // Đồng bộ cấu hình trạm 1 lần sau khi đăng nhập vào nhánh /config.json
  if (!configUploaded) {
    JsonDocument cfg;
    cfg["name"] = DEVICE_NAME;
    cfg["water_sensor"] = "jsn_sr04t";
    cfg["sensor_height_cm"] = FloodWatchWater::kMountHeightMm / 10.0;
    String cfgPayload;
    serializeJson(cfg, cfgPayload);
    String cfgUrl = baseUrl + "/devices/" + deviceUid + "/config.json?auth=" + idToken;
    int cfgCode = patchFirebaseJson(cfgUrl, cfgPayload);
    if (cfgCode == 200 || cfgCode == 204) {
      configUploaded = true;
    }
  }

  // Khi mất GPS (valid == false), xóa ngay tọa độ lat/lng trên Firebase để không còn hiển thị ở vị trí cũ
  JsonDocument body;
  body["gps_valid"] = valid;
  body["satellites"] = sample.satellites;
  body["updated_at"][".sv"] = "timestamp";
  if (valid) {
    body["lat"] = sample.lat;
    body["lng"] = sample.lng;
    body["fix_at"][".sv"] = "timestamp";
  } else {
    body["lat"] = nullptr;
    body["lng"] = nullptr;
    body["fix_at"] = nullptr;
  }

  const FloodWatchWater::Sample water = FloodWatchWater::read();
  const uint32_t waterNowMs = millis();
  body["water_source"] = "jsn_sr04t";
  body["water_valid"] = water.valid;
  if (water.valid) {
    const uint32_t waterAgeMs = waterNowMs >= water.capturedAt ? (waterNowMs - water.capturedAt) : 0;
    body["water_level_cm"] = water.waterLevelMm / 10.0;
    body["distance_cm"] = water.distanceMm / 10.0;
    body["water_sample_age_ms"] = waterAgeMs;
  } else {
    body["water_level_cm"] = nullptr;
    body["distance_cm"] = nullptr;
    body["water_sample_age_ms"] = nullptr;
  }

  String payload;
  serializeJson(body, payload);

  String url = baseUrl + "/devices/" + deviceUid + "/telemetry.json?auth=" + idToken;

  const uint32_t startedAt = millis();
  int code = patchFirebaseJson(url, payload);
  const uint32_t elapsedMs = millis() - startedAt;

  if (code == 401) {
    idToken = ""; // Token hết hạn, đăng nhập lại ở chu kỳ kế
    closeFirebaseConnection();
  }
  const bool ok = (code == 200 || code == 204);
  if (ok) {
    configUploaded = true;
  }
  FloodWatchOled::updateFirebase(ok, code);
  Serial.printf("[Firebase] PATCH HTTP %d (%lu ms) | Nước: %s | GPS: %s (%lu sat)\n",
                code,
                static_cast<unsigned long>(elapsedMs),
                water.valid ? String(water.waterLevelMm / 10.0, 1).c_str() : "ERR",
                valid ? "Fix OK" : "Chờ fix",
                static_cast<unsigned long>(sample.satellites));
  return ok;
}

void setup() {
  Serial.begin(115200);
  delay(100);
  FloodWatchWater::begin();
  FloodWatchSender::begin();
  FloodWatchOled::begin();
  Serial.println("\n=== Khởi động trạm quan trắc ESP32 FloodWatch ===");

  // Cấu hình sẵn chứng chỉ gốc 1 lần cho kết nối Firebase TLS Keep-Alive
  firebaseClient.setCACert(GOOGLE_ROOTS_PEM);
  firebaseClient.setHandshakeTimeout(8);

  gpsSerial.setRxBufferSize(2048);
  gpsSerial.begin(GPS_BAUD, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
  if (xTaskCreate(gpsTask, "gps-reader", 4096, nullptr, 2, nullptr) != pdPASS) {
    Serial.println("[Lỗi] Không thể khởi tạo GPS task.");
    return;
  }

  configured = String(WIFI_SSID) != "YOUR_WIFI_SSID" && String(WIFI_SSID).length() > 0;
  if (!configured) {
    Serial.println("[Cảnh báo] Chưa cấu hình Wi-Fi trong floodwatch_config.h!");
    return;
  }

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false); // Tắt Wi-Fi modem sleep để giảm độ trễ gói tin Firebase & ESP-NOW
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  lastWifiAttempt = millis();
  Serial.println("[Wi-Fi] Đang kết nối mạng...");
}

void loop() {
  delay(10);
  if (!configured) return;

  // Xử lý trạng thái kết nối Wi-Fi
  if (WiFi.status() != WL_CONNECTED) {
    if (wifiWasConnected) {
      wifiWasConnected = false;
      FloodWatchOled::updateFirebase(false, 0);
      closeFirebaseConnection();
      Serial.println("[Wi-Fi] Mất kết nối mạng!");
    }
    if (millis() - lastWifiAttempt >= 10000) {
      lastWifiAttempt = millis();
      WiFi.reconnect();
      Serial.println("[Wi-Fi] Đang kết nối lại...");
    }
    return;
  }

  if (!wifiWasConnected) {
    wifiWasConnected = true;
    Serial.printf("[Wi-Fi] Đã kết nối! IP: %s\n", WiFi.localIP().toString().c_str());
    // Khởi động đồng bộ NTP ngay khi vừa có Wi-Fi để tránh bị trễ chu kỳ SNTP
    configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
  }

  // Đồng bộ thời gian NTP (bắt buộc cho HTTPS TLS)
  time_t now = time(nullptr);
  if (now < 1700000000) {
    if (millis() - lastNtpLog >= 3000) {
      lastNtpLog = millis();
      Serial.println("[Time] Đang đồng bộ thời gian NTP qua Internet...");
    }
    return;
  }
  if (!ntpSynced) {
    ntpSynced = true;
    Serial.println("[Time] Đồng bộ thời gian NTP thành công!");
  }

  // Chu kỳ gửi dữ liệu
  if (millis() - lastAttempt < retryInterval) return;

  bool ok = true;
  if (idToken.isEmpty() || millis() - signedInAt >= tokenLifetimeMs) {
    ok = signIn();
  }
  if (ok) {
    ok = uploadTelemetry();
  }

  retryInterval = ok ? UPLOAD_INTERVAL_MS : 2000;
  lastAttempt = millis();
}
