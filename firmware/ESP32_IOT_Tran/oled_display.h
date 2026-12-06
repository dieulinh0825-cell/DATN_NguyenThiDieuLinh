#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include "jsn_sr04t_water.h"

namespace FloodWatchOled {

constexpr uint8_t kSdaPin = 21;
constexpr uint8_t kSclPin = 22;
constexpr uint8_t kLedWifiPin = LED_WIFI_PIN;
constexpr uint8_t kLedGpsPin = LED_GPS_PIN;
constexpr uint8_t kLedWaterPin = LED_WATER_PIN;
constexpr uint8_t kWidth = 128;
constexpr uint8_t kHeight = 64;
constexpr uint32_t kRefreshIntervalMs = 250;

struct StatusSnapshot {
  double lat = 0;
  double lng = 0;
  uint32_t satellites = 0;
  bool gpsValid = false;
  bool firebaseOk = false;
  int lastHttpCode = 0;
};

static portMUX_TYPE statusMutex = portMUX_INITIALIZER_UNLOCKED;
static StatusSnapshot latestStatus;
static uint8_t i2cAddr = 0x3C;
static bool oledReady = false;
static uint8_t frameBuffer[kWidth * (kHeight / 8)];

// Bảng font ASCII 5x7 chuẩn (từ 0x20 đến 0x7E)
static const uint8_t kFont5x7[][5] PROGMEM = {
  {0x00, 0x00, 0x00, 0x00, 0x00}, // ' '
  {0x00, 0x00, 0x5F, 0x00, 0x00}, // '!'
  {0x00, 0x07, 0x00, 0x07, 0x00}, // '"'
  {0x14, 0x7F, 0x14, 0x7F, 0x14}, // '#'
  {0x24, 0x2A, 0x7F, 0x2A, 0x12}, // '$'
  {0x23, 0x13, 0x08, 0x64, 0x62}, // '%'
  {0x36, 0x49, 0x55, 0x22, 0x50}, // '&'
  {0x00, 0x05, 0x03, 0x00, 0x00}, // '''
  {0x00, 0x1C, 0x22, 0x41, 0x00}, // '('
  {0x00, 0x41, 0x22, 0x1C, 0x00}, // ')'
  {0x14, 0x08, 0x3E, 0x08, 0x14}, // '*'
  {0x08, 0x08, 0x3E, 0x08, 0x08}, // '+'
  {0x00, 0x50, 0x30, 0x00, 0x00}, // ','
  {0x08, 0x08, 0x08, 0x08, 0x08}, // '-'
  {0x00, 0x60, 0x60, 0x00, 0x00}, // '.'
  {0x20, 0x10, 0x08, 0x04, 0x02}, // '/'
  {0x3E, 0x51, 0x49, 0x45, 0x3E}, // '0'
  {0x00, 0x42, 0x7F, 0x40, 0x00}, // '1'
  {0x42, 0x61, 0x51, 0x49, 0x46}, // '2'
  {0x21, 0x41, 0x45, 0x4B, 0x31}, // '3'
  {0x18, 0x14, 0x12, 0x7F, 0x10}, // '4'
  {0x27, 0x45, 0x45, 0x45, 0x39}, // '5'
  {0x3C, 0x4A, 0x49, 0x49, 0x30}, // '6'
  {0x01, 0x71, 0x09, 0x05, 0x03}, // '7'
  {0x36, 0x49, 0x49, 0x49, 0x36}, // '8'
  {0x06, 0x49, 0x49, 0x29, 0x1E}, // '9'
  {0x00, 0x36, 0x36, 0x00, 0x00}, // ':'
  {0x00, 0x56, 0x36, 0x00, 0x00}, // ';'
  {0x08, 0x14, 0x22, 0x41, 0x00}, // '<'
  {0x14, 0x14, 0x14, 0x14, 0x14}, // '='
  {0x00, 0x41, 0x22, 0x14, 0x08}, // '>'
  {0x02, 0x01, 0x51, 0x09, 0x06}, // '?'
  {0x32, 0x49, 0x79, 0x41, 0x3E}, // '@'
  {0x7E, 0x11, 0x11, 0x11, 0x7E}, // 'A'
  {0x7F, 0x49, 0x49, 0x49, 0x36}, // 'B'
  {0x3E, 0x41, 0x41, 0x41, 0x22}, // 'C'
  {0x7F, 0x41, 0x41, 0x22, 0x1C}, // 'D'
  {0x7F, 0x49, 0x49, 0x49, 0x41}, // 'E'
  {0x7F, 0x09, 0x09, 0x09, 0x01}, // 'F'
  {0x3E, 0x41, 0x49, 0x49, 0x7A}, // 'G'
  {0x7F, 0x08, 0x08, 0x08, 0x7F}, // 'H'
  {0x00, 0x41, 0x7F, 0x41, 0x00}, // 'I'
  {0x20, 0x40, 0x41, 0x3F, 0x01}, // 'J'
  {0x7F, 0x08, 0x14, 0x22, 0x41}, // 'K'
  {0x7F, 0x40, 0x40, 0x40, 0x40}, // 'L'
  {0x7F, 0x02, 0x0C, 0x02, 0x7F}, // 'M'
  {0x7F, 0x04, 0x08, 0x10, 0x7F}, // 'N'
  {0x3E, 0x41, 0x41, 0x41, 0x3E}, // 'O'
  {0x7F, 0x09, 0x09, 0x09, 0x06}, // 'P'
  {0x3E, 0x41, 0x51, 0x21, 0x5E}, // 'Q'
  {0x7F, 0x09, 0x19, 0x29, 0x46}, // 'R'
  {0x46, 0x49, 0x49, 0x49, 0x31}, // 'S'
  {0x01, 0x01, 0x7F, 0x01, 0x01}, // 'T'
  {0x3F, 0x40, 0x40, 0x40, 0x3F}, // 'U'
  {0x1F, 0x20, 0x40, 0x20, 0x1F}, // 'V'
  {0x3F, 0x40, 0x38, 0x40, 0x3F}, // 'W'
  {0x63, 0x14, 0x08, 0x14, 0x63}, // 'X'
  {0x07, 0x08, 0x70, 0x08, 0x07}, // 'Y'
  {0x61, 0x51, 0x49, 0x45, 0x43}, // 'Z'
  {0x00, 0x7F, 0x41, 0x41, 0x00}, // '['
  {0x02, 0x04, 0x08, 0x10, 0x20}, // '\'
  {0x00, 0x41, 0x41, 0x7F, 0x00}, // ']'
  {0x04, 0x02, 0x01, 0x02, 0x04}, // '^'
  {0x40, 0x40, 0x40, 0x40, 0x40}, // '_'
  {0x00, 0x01, 0x02, 0x04, 0x00}, // '`'
  {0x20, 0x54, 0x54, 0x54, 0x78}, // 'a'
  {0x7F, 0x48, 0x44, 0x44, 0x38}, // 'b'
  {0x38, 0x44, 0x44, 0x44, 0x20}, // 'c'
  {0x38, 0x44, 0x44, 0x48, 0x7F}, // 'd'
  {0x38, 0x54, 0x54, 0x54, 0x18}, // 'e'
  {0x08, 0x7E, 0x09, 0x01, 0x02}, // 'f'
  {0x0C, 0x52, 0x52, 0x52, 0x3E}, // 'g'
  {0x7F, 0x08, 0x04, 0x04, 0x78}, // 'h'
  {0x00, 0x44, 0x7D, 0x40, 0x00}, // 'i'
  {0x20, 0x40, 0x44, 0x3D, 0x00}, // 'j'
  {0x7F, 0x10, 0x28, 0x44, 0x00}, // 'k'
  {0x00, 0x41, 0x7F, 0x40, 0x00}, // 'l'
  {0x7C, 0x04, 0x18, 0x04, 0x78}, // 'm'
  {0x7C, 0x08, 0x04, 0x04, 0x78}, // 'n'
  {0x38, 0x44, 0x44, 0x44, 0x38}, // 'o'
  {0x7C, 0x14, 0x14, 0x14, 0x08}, // 'p'
  {0x08, 0x14, 0x14, 0x18, 0x7C}, // 'q'
  {0x7C, 0x08, 0x04, 0x04, 0x08}, // 'r'
  {0x48, 0x54, 0x54, 0x54, 0x20}, // 's'
  {0x04, 0x3F, 0x44, 0x40, 0x20}, // 't'
  {0x3C, 0x40, 0x40, 0x20, 0x7C}, // 'u'
  {0x1C, 0x20, 0x40, 0x20, 0x1C}, // 'v'
  {0x3C, 0x40, 0x30, 0x40, 0x3C}, // 'w'
  {0x44, 0x28, 0x10, 0x28, 0x44}, // 'x'
  {0x0C, 0x50, 0x50, 0x50, 0x3C}, // 'y'
  {0x44, 0x64, 0x54, 0x4C, 0x44}, // 'z'
  {0x00, 0x08, 0x36, 0x41, 0x00}, // '{'
  {0x00, 0x00, 0x7F, 0x00, 0x00}, // '|'
  {0x00, 0x41, 0x36, 0x08, 0x00}, // '}'
  {0x10, 0x08, 0x08, 0x10, 0x08}  // '~'
};

static bool sendCommand(uint8_t cmd) {
  Wire.beginTransmission(i2cAddr);
  Wire.write(0x00);
  Wire.write(cmd);
  return Wire.endTransmission() == 0;
}

static bool probeAddress(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

static void clearBuffer() {
  memset(frameBuffer, 0, sizeof(frameBuffer));
}

static void drawPixel(int16_t x, int16_t y, bool on = true) {
  if (x < 0 || x >= kWidth || y < 0 || y >= kHeight) return;
  const uint16_t idx = x + (y / 8) * kWidth;
  const uint8_t mask = 1U << (y & 7);
  if (on) {
    frameBuffer[idx] |= mask;
  } else {
    frameBuffer[idx] &= ~mask;
  }
}

static void drawHLine(int16_t x, int16_t y, int16_t w) {
  for (int16_t i = 0; i < w; ++i) {
    drawPixel(x + i, y, true);
  }
}

static void drawChar(int16_t x, int16_t y, char c, uint8_t scale = 1) {
  if (c < 0x20 || c > 0x7E) c = '?';
  const uint8_t *glyph = kFont5x7[c - 0x20];
  for (uint8_t col = 0; col < 5; ++col) {
    const uint8_t bits = pgm_read_byte(&glyph[col]);
    for (uint8_t row = 0; row < 7; ++row) {
      if (bits & (1U << row)) {
        for (uint8_t dx = 0; dx < scale; ++dx) {
          for (uint8_t dy = 0; dy < scale; ++dy) {
            drawPixel(x + col * scale + dx, y + row * scale + dy, true);
          }
        }
      }
    }
  }
}

static void drawText(int16_t x, int16_t y, const char *text, uint8_t scale = 1) {
  if (!text) return;
  int16_t cursorX = x;
  while (*text) {
    if (cursorX + 5 * scale > kWidth) break;
    drawChar(cursorX, y, *text++, scale);
    cursorX += 6 * scale;
  }
}

static bool flushBuffer() {
  if (!oledReady) return false;
  if (!sendCommand(0x21) || !sendCommand(0) || !sendCommand(kWidth - 1) ||
      !sendCommand(0x22) || !sendCommand(0) || !sendCommand((kHeight / 8) - 1)) {
    oledReady = false;
    return false;
  }

  for (uint16_t i = 0; i < sizeof(frameBuffer); i += 16) {
    Wire.beginTransmission(i2cAddr);
    Wire.write(0x40);
    Wire.write(&frameBuffer[i], 16);
    if (Wire.endTransmission() != 0) {
      oledReady = false;
      return false;
    }
  }
  return true;
}

static bool initPanel() {
  const uint8_t initSeq[] = {
    0xAE,       // Display OFF
    0xD5, 0x80, // Set display clock divide ratio/oscillator frequency
    0xA8, 0x3F, // Set multiplex ratio (1 to 64)
    0xD3, 0x00, // Set display offset
    0x40,       // Set start line address
    0x8D, 0x14, // Enable charge pump regulator
    0x20, 0x00, // Memory addressing mode: Horizontal
    0xA1,       // Set segment re-map (col 127 mapped to SEG0)
    0xC8,       // Set COM output scan direction (remapped)
    0xDA, 0x12, // Set COM pins hardware configuration (128x64)
    0x81, 0xCF, // Set contrast control
    0xD9, 0xF1, // Set pre-charge period
    0xDB, 0x40, // Set VCOMH deselect level
    0xA4,       // Entire display ON (resume to RAM content)
    0xA6,       // Set normal display
    0xAF        // Display ON
  };
  for (size_t i = 0; i < sizeof(initSeq); ++i) {
    if (!sendCommand(initSeq[i])) return false;
  }
  return true;
}

static void updateGps(double lat, double lng, uint32_t satellites, bool valid) {
  portENTER_CRITICAL(&statusMutex);
  latestStatus.lat = lat;
  latestStatus.lng = lng;
  latestStatus.satellites = satellites;
  latestStatus.gpsValid = valid;
  portEXIT_CRITICAL(&statusMutex);
}

static void updateFirebase(bool ok, int httpCode) {
  portENTER_CRITICAL(&statusMutex);
  latestStatus.firebaseOk = ok;
  latestStatus.lastHttpCode = httpCode;
  portEXIT_CRITICAL(&statusMutex);
}

static void updateStatusLeds(bool wifiOk, bool gpsOk, bool waterOk) {
  digitalWrite(kLedWifiPin, wifiOk ? HIGH : LOW);
  digitalWrite(kLedGpsPin, gpsOk ? HIGH : LOW);
  digitalWrite(kLedWaterPin, waterOk ? HIGH : LOW);
}

static void renderFrame(bool wifiConnected, const StatusSnapshot &status, const FloodWatchWater::Sample &water) {
  clearBuffer();

  // Dòng tiêu đề (y = 0): Trạng thái 3 thành phần (Wi-Fi, GPS, Nước) & Cloud
  char header[24];
  snprintf(header, sizeof(header), "W:%s G:%s N:%s C:%s",
           wifiConnected ? "OK" : "--",
           status.gpsValid ? "OK" : "--",
           water.valid ? "OK" : "--",
           status.firebaseOk ? "OK" : "--");
  drawText(0, 0, header, 1);
  drawHLine(0, 9, kWidth);

  // Mực nước chữ lớn 2x (y = 13)
  char waterLine[16];
  if (water.valid) {
    snprintf(waterLine, sizeof(waterLine), "MN:%5.1fcm", water.waterLevelMm / 10.0);
  } else {
    snprintf(waterLine, sizeof(waterLine), "MN: --- cm");
  }
  drawText(0, 13, waterLine, 2);

  // Khoảng cách đo thực tế từ cảm biến (y = 33)
  char distLine[24];
  if (water.valid) {
    snprintf(distLine, sizeof(distLine), "KC: %.1fcm (Cao %ld)",
             water.distanceMm / 10.0,
             static_cast<long>(FloodWatchWater::kMountHeightMm / 10));
  } else {
    snprintf(distLine, sizeof(distLine), "KC: Loi CB sieu am");
  }
  drawText(0, 33, distLine, 1);
  drawHLine(0, 43, kWidth);

  // Trạng thái GPS & tọa độ (y = 46 và y = 56)
  char gpsLine1[24];
  char gpsLine2[24];
  if (status.gpsValid) {
    snprintf(gpsLine1, sizeof(gpsLine1), "GPS: Fix OK  Sat:%lu",
             static_cast<unsigned long>(status.satellites));
    snprintf(gpsLine2, sizeof(gpsLine2), "%.5f, %.5f", status.lat, status.lng);
  } else {
    snprintf(gpsLine1, sizeof(gpsLine1), "GPS: Cho fix Sat:%lu",
             static_cast<unsigned long>(status.satellites));
    snprintf(gpsLine2, sizeof(gpsLine2), "IP: %s",
             wifiConnected ? WiFi.localIP().toString().c_str() : "Chua ket noi");
  }
  drawText(0, 46, gpsLine1, 1);
  drawText(0, 56, gpsLine2, 1);

  flushBuffer();
}

static bool tryConnectPanel() {
  if (probeAddress(0x3C)) {
    i2cAddr = 0x3C;
    oledReady = initPanel();
  } else if (probeAddress(0x3D)) {
    i2cAddr = 0x3D;
    oledReady = initPanel();
  } else {
    oledReady = false;
  }
  return oledReady;
}

static void displayTask(void *) {
  for (;;) {
    StatusSnapshot status;
    portENTER_CRITICAL(&statusMutex);
    status = latestStatus;
    portEXIT_CRITICAL(&statusMutex);

    const FloodWatchWater::Sample water = FloodWatchWater::read();
    const bool wifiConnected = WiFi.status() == WL_CONNECTED;

    // Luôn cập nhật 3 LED trạng thái (IO25: Wi-Fi, IO26: GPS, IO27: Cảm biến nước)
    updateStatusLeds(wifiConnected, status.gpsValid, water.valid);

    if (!oledReady) {
      if (tryConnectPanel()) {
        Serial.printf("[OLED] Đã kết nối màn hình SSD1306 (0x%02X).\n", i2cAddr);
      }
    }
    if (oledReady) {
      renderFrame(wifiConnected, status, water);
    }
    vTaskDelay(pdMS_TO_TICKS(kRefreshIntervalMs));
  }
}

static void begin() {
  pinMode(kLedWifiPin, OUTPUT);
  pinMode(kLedGpsPin, OUTPUT);
  pinMode(kLedWaterPin, OUTPUT);
  updateStatusLeds(false, false, false);
  Serial.printf("[LED] Wi-Fi=GPIO%u | GPS=GPIO%u | Nước=GPIO%u.\n",
                kLedWifiPin, kLedGpsPin, kLedWaterPin);

  Wire.begin(kSdaPin, kSclPin);
  Wire.setClock(400000);

  if (tryConnectPanel()) {
    StatusSnapshot status;
    const FloodWatchWater::Sample water = FloodWatchWater::read();
    renderFrame(WiFi.status() == WL_CONNECTED, status, water);
    Serial.printf("[OLED] SSD1306 0.96\" I2C (0x%02X) sẵn sàng | SDA=GPIO%u SCL=GPIO%u.\n",
                  i2cAddr, kSdaPin, kSclPin);
  } else {
    Serial.println("[OLED] Chưa tìm thấy màn hình OLED I2C (0x3C/0x3D) trên SDA=21, SCL=22. Sẽ tự thử lại...");
  }

  if (xTaskCreate(displayTask, "oled-display", 3072, nullptr, 1, nullptr) != pdPASS) {
    Serial.println("[OLED] Không thể khởi tạo OLED task.");
  }
}

} // namespace FloodWatchOled
