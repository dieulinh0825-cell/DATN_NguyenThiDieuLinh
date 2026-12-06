#pragma once

#include <Arduino.h>
#include <SoftwareSerial.h>

namespace FloodWatchAudio {

// Cấu hình chân kết nối DFPlayer Mini trên ESP8266 (NodeMCU / Wemos D1 Mini):
// - Chân D5 (GPIO14) của ESP8266 -> nối với chân TX của DFPlayer Mini
// - Chân D4 (GPIO2) của ESP8266 -> nối qua điện trở 1kΩ vào chân RX của DFPlayer Mini
constexpr uint8_t kEspRxPin = 14; // D
constexpr uint8_t kEspTxPin = 2; // D4
constexpr uint8_t kDefaultVolume = 28; // Âm lượng từ 0 đến 30

// Ngưỡng cảnh báo theo đơn vị mm 
constexpr int32_t kLevel1Mm = 200; // >= 10 cm: Phát Muc1.mp3 (Track 1)
constexpr int32_t kLevel2Mm = 400; // >= 30 cm: Phát Muc2.mp3 (Track 2)
constexpr int32_t kLevel3Mm = 500; // >= 50 cm: Phát Muc3.mp3 (Track 3)

// Độ trễ biên độ (Hysteresis = 2.0 cm = 20 mm) khi hạ mức để chống nhảy qua lại ở ranh giới (VD: 29.8 cm <-> 30.1 cm)
constexpr int32_t kHysteresisMm = 20;

// Thời gian chờ mực nước ổn định liên tục ở một mức mới trước khi xác nhận đổi mức cảnh báo (3 giây)
constexpr uint32_t kStabilizeTimeMs = 3000;

// Chu kỳ lặp lại thông báo khi vẫn giữ nguyên ở cùng một mức cảnh báo (15 giây)
constexpr uint32_t kRepeatIntervalMs = 15000;

static SoftwareSerial dfSerial(kEspRxPin, kEspTxPin);
static uint8_t currentAlertLevel = 0;   // Mức cảnh báo đã xác nhận ổn định hiện tại
static uint8_t candidateAlertLevel = 0; // Mức cảnh báo đang chờ ổn định
static uint32_t candidateSinceMs = 0;   // Thời điểm bắt đầu ghi nhận mức mới
static uint32_t lastPlayedAt = 0;       // Thời điểm phát loa gần nhất

// Gửi khung lệnh 10-byte chuẩn của DFPlayer Mini trực tiếp qua UART (không cần cài thêm thư viện ngoài)
static void sendCommand(uint8_t cmd, uint16_t param = 0) {
  uint8_t frame[10];
  frame[0] = 0x7E; // Start byte
  frame[1] = 0xFF; // Version
  frame[2] = 0x06; // Length
  frame[3] = cmd;  // Command
  frame[4] = 0x00; // No feedback
  frame[5] = static_cast<uint8_t>((param >> 8) & 0xFF);
  frame[6] = static_cast<uint8_t>(param & 0xFF);

  uint16_t sum = 0;
  for (uint8_t i = 1; i <= 6; ++i) {
    sum += frame[i];
  }
  const uint16_t checksum = static_cast<uint16_t>(0xFFFF - sum + 1);
  frame[7] = static_cast<uint8_t>((checksum >> 8) & 0xFF);
  frame[8] = static_cast<uint8_t>(checksum & 0xFF);
  frame[9] = 0xEF; // End byte

  dfSerial.write(frame, sizeof(frame));
}

// Tính mức cảnh báo có áp dụng vùng trễ (Hysteresis) theo mức hiện tại để chống dao động sóng nước
static uint8_t computeAlertLevelWithHysteresis(int32_t waterLevelMm, uint8_t activeLevel) {
  // Khi tăng mức: cần vượt đúng ngưỡng 10 / 30 / 50 cm
  // Khi giảm mức: phải tụt xuống thấp hơn ngưỡng 2 cm mới hạ mức
  const int32_t thresh3 = (activeLevel >= 3) ? (kLevel3Mm - kHysteresisMm) : kLevel3Mm;
  const int32_t thresh2 = (activeLevel >= 2) ? (kLevel2Mm - kHysteresisMm) : kLevel2Mm;
  const int32_t thresh1 = (activeLevel >= 1) ? (kLevel1Mm - kHysteresisMm) : kLevel1Mm;

  if (waterLevelMm >= thresh3) return 3;
  if (waterLevelMm >= thresh2) return 2;
  if (waterLevelMm >= thresh1) return 1;
  return 0;
}

static void playTrackForLevel(uint8_t level) {
  if (level == 0) {
    sendCommand(0x16, 0); // 0x16: Stop playback
    return;
  }
  sendCommand(0x03, level);
  Serial.printf("[DFPlayer] >>> PHAT CANH BAO MUC %u (Muc%u.mp3) <<<\n", level, level);
}

static void begin() {
  dfSerial.begin(9600);
  delay(500); // Chờ DFPlayer Mini khởi động ổn định sau khi cấp nguồn
  sendCommand(0x3F, 0x00);           // Khởi tạo nguồn phát (TF Card)
  delay(100);
  sendCommand(0x06, kDefaultVolume); // Đặt âm lượng (0..30)
  delay(50);
  Serial.printf("[DFPlayer] Sẵn sàng | ESP RX=D6(GPIO%u) TX=D5(GPIO%u) | Âm lượng: %u/30 | Chờ ổn định: %lus\n",
                kEspRxPin, kEspTxPin, kDefaultVolume,
                static_cast<unsigned long>(kStabilizeTimeMs / 1000));
}

// Gọi khi nhận được số đo mực nước hợp lệ mới từ ESP-NOW
static void updateWaterLevel(int32_t waterLevelMm) {
  const uint32_t now = millis();
  const uint8_t detectedLevel = computeAlertLevelWithHysteresis(waterLevelMm, currentAlertLevel);

  // 1. Nếu mức đo được khác với mức ứng viên đang theo dõi -> bắt đầu đếm lại thời gian chờ ổn định
  if (detectedLevel != candidateAlertLevel) {
    candidateAlertLevel = detectedLevel;
    candidateSinceMs = now;
    if (candidateAlertLevel != currentAlertLevel) {
      Serial.printf("[DFPlayer] Phát hiện mức %u (%.1f cm) -> Đang chờ ổn định %lu giây...\n",
                    candidateAlertLevel, waterLevelMm / 10.0,
                    static_cast<unsigned long>(kStabilizeTimeMs / 1000));
    }
    return;
  }

  // 2. Nếu đang ở mức mới nhưng chưa đủ thời gian ổn định (3 giây liên tục) -> tiếp tục chờ
  if (candidateAlertLevel != currentAlertLevel) {
    if (now - candidateSinceMs < kStabilizeTimeMs) {
      return;
    }

    // Đã giữ ổn định ở mức mới đủ 3 giây liên tục -> Xác nhận đổi mức!
    currentAlertLevel = candidateAlertLevel;
    if (currentAlertLevel == 0) {
      playTrackForLevel(0);
      Serial.println("[DFPlayer] Mực nước đã ổn định dưới ngưỡng cảnh báo -> Dừng phát.");
    } else {
      lastPlayedAt = now;
      playTrackForLevel(currentAlertLevel);
    }
    return;
  }

  // 3. Nếu vẫn giữ ở mức cảnh báo hiện tại: chỉ lặp lại khi đã qua đủ 15 giây
  if (currentAlertLevel > 0 && (now - lastPlayedAt >= kRepeatIntervalMs)) {
    lastPlayedAt = now;
    playTrackForLevel(currentAlertLevel);
  }
}

// Gọi trong vòng lặp poll() để đảm bảo giữ đúng chu kỳ lặp 15s ngay cả giữa các gói tin
static void tick() {
  if (currentAlertLevel == 0) return;
  const uint32_t now = millis();
  if (now - lastPlayedAt >= kRepeatIntervalMs) {
    lastPlayedAt = now;
    playTrackForLevel(currentAlertLevel);
  }
}

// Gọi khi mất tín hiệu ESP-NOW hoàn toàn (> 3 giây) để dừng lặp cảnh báo cũ
static void resetAlert() {
  candidateAlertLevel = 0;
  candidateSinceMs = millis();
  if (currentAlertLevel != 0) {
    currentAlertLevel = 0;
    playTrackForLevel(0);
  }
}

} // namespace FloodWatchAudio
