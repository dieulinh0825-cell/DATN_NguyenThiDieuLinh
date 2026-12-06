#pragma once

#include <Arduino.h>

namespace FloodWatchWater {

constexpr uint8_t kTrigPin = 4;
constexpr uint8_t kEchoPin = 18;
constexpr int32_t kMountHeightMm = SENSOR_MOUNT_HEIGHT_CM * 10; // Probe face to dry road, pointing down.
constexpr int32_t kMinDistanceMm = 200;  // Minimum physical range of JSN-SR04T (20 cm).
constexpr int32_t kMaxDistanceMm = kMountHeightMm + 50; // Reject echoes >5 cm beyond the mounted floor.
constexpr uint32_t kEchoTimeoutUs = 40000;
constexpr uint32_t kSampleMaxAgeMs = 2000;

struct Sample {
  int32_t distanceMm = -1;
  int32_t waterLevelMm = -1;
  uint32_t capturedAt = 0;
  bool valid = false;
};

static portMUX_TYPE sampleMutex = portMUX_INITIALIZER_UNLOCKED;
static Sample latestSample;

// Capture ECHO edges even while the sensor task is yielding to Wi-Fi/GPS.
static portMUX_TYPE echoMutex = portMUX_INITIALIZER_UNLOCKED;
static volatile bool echoArmed = false;
static volatile bool echoRose = false;
static volatile bool echoDone = false;
static volatile uint32_t echoStartedAt = 0;
static volatile uint32_t echoWidthUs = 0;
static constexpr uint32_t kMinEchoPulseUs = 150; // Ignore <150us noise/ringing glitches (~2.5 cm).

enum class MeasurementStatus : uint8_t { Ok, NoRise, NoFall, Busy, TooNear, TooFar };
struct Measurement {
  MeasurementStatus status = MeasurementStatus::NoRise;
  int32_t distanceMm = -1;
};

static void ARDUINO_ISR_ATTR onEchoChange() {
  portENTER_CRITICAL_ISR(&echoMutex);
  if (echoArmed && !echoDone) {
    const uint32_t now = micros();
    if (digitalRead(kEchoPin) == HIGH) {
      if (!echoRose) {
        echoStartedAt = now;
        echoRose = true;
      }
    } else if (echoRose) {
      const uint32_t width = now - echoStartedAt;
      if (width >= kMinEchoPulseUs) {
        echoWidthUs = width;
        echoDone = true;
      } else {
        // Short glitch before the real echo pulse; re-arm for the actual rising edge.
        echoRose = false;
      }
    }
  }
  portEXIT_CRITICAL_ISR(&echoMutex);
}

static Sample read() {
  Sample sample;
  portENTER_CRITICAL(&sampleMutex);
  sample = latestSample;
  portEXIT_CRITICAL(&sampleMutex);
  if (!sample.valid || millis() - sample.capturedAt >= kSampleMaxAgeMs) {
    sample.valid = false;
    sample.distanceMm = -1;
    sample.waterLevelMm = -1;
  }
  return sample;
}

static Measurement measureDistanceMm() {
  Measurement result;
  // Do not trigger another measurement while the previous echo is still HIGH.
  if (digitalRead(kEchoPin) == HIGH) {
    result.status = MeasurementStatus::Busy;
    return result;
  }
  digitalWrite(kTrigPin, LOW);
  delayMicroseconds(3);
  portENTER_CRITICAL(&echoMutex);
  echoRose = false;
  echoDone = false;
  echoWidthUs = 0;
  echoArmed = true; // Arm BEFORE TRIG; pulseIn can miss a pulse already started.
  portEXIT_CRITICAL(&echoMutex);
  const uint32_t triggeredAt = micros();
  digitalWrite(kTrigPin, HIGH);
  delayMicroseconds(20);
  digitalWrite(kTrigPin, LOW);
  bool done = false;
  while (micros() - triggeredAt < kEchoTimeoutUs) {
    portENTER_CRITICAL(&echoMutex);
    done = echoDone;
    portEXIT_CRITICAL(&echoMutex);
    if (done) break;
    vTaskDelay(1); // ISR measures pulse width; this wait does not time the pulse.
  }
  portENTER_CRITICAL(&echoMutex);
  echoArmed = false;
  done = echoDone;
  const bool rose = echoRose;
  const uint32_t echoUs = echoWidthUs;
  const uint32_t finishedAfterUs = (echoStartedAt - triggeredAt) + echoUs;
  portEXIT_CRITICAL(&echoMutex);
  if (!done || finishedAfterUs > kEchoTimeoutUs) {
    result.status = rose ? MeasurementStatus::NoFall : MeasurementStatus::NoRise;
    return result;
  }
  // Round-trip time: distance_cm = echo_us / 58 (module datasheet).
  result.distanceMm = static_cast<int32_t>((echoUs * 10UL + 29UL) / 58UL);
  result.status = result.distanceMm < kMinDistanceMm ? MeasurementStatus::TooNear
    : result.distanceMm > kMaxDistanceMm ? MeasurementStatus::TooFar
    : MeasurementStatus::Ok;
  return result;
}

static void sensorTask(void *) {
  uint32_t lastLogAt = 0;
  Measurement window[5] = {};
  uint8_t windowIdx = 0;
  uint8_t filled = 0;
  int32_t lastEchoMm = -1;
  uint32_t lastValidAt = 0;
  vTaskDelay(pdMS_TO_TICKS(200));

  for (;;) {
    const Measurement measurement = measureDistanceMm();
    if (measurement.distanceMm >= 0) lastEchoMm = measurement.distanceMm;
    if (measurement.status == MeasurementStatus::Ok) {
      lastValidAt = millis();
    }
    window[windowIdx] = measurement;
    windowIdx = (windowIdx + 1) % 5;
    if (filled < 5) ++filled;

    int32_t distances[5];
    uint8_t count = 0;
    uint8_t noRise = 0, noFall = 0, busy = 0, tooNear = 0, tooFar = 0;
    for (uint8_t i = 0; i < filled; ++i) {
      const Measurement &m = window[i];
      switch (m.status) {
        case MeasurementStatus::NoRise: ++noRise; break;
        case MeasurementStatus::NoFall: ++noFall; break;
        case MeasurementStatus::Busy: ++busy; break;
        case MeasurementStatus::TooNear: ++tooNear; break;
        case MeasurementStatus::TooFar: ++tooFar; break;
        case MeasurementStatus::Ok: {
          const int32_t distance = m.distanceMm;
          uint8_t j = count;
          while (j > 0 && distances[j - 1] > distance) {
            distances[j] = distances[j - 1];
            --j;
          }
          distances[j] = distance;
          ++count;
          break;
        }
      }
    }

    Sample sample;
    sample.capturedAt = lastValidAt;
    if (count >= 3 && (millis() - lastValidAt) < kSampleMaxAgeMs) {
      sample.distanceMm = count % 2 ? distances[count / 2]
        : (distances[count / 2 - 1] + distances[count / 2]) / 2;
      sample.waterLevelMm = kMountHeightMm - sample.distanceMm;
      if (sample.waterLevelMm < 0) sample.waterLevelMm = 0;
      sample.valid = true;
    }
    portENTER_CRITICAL(&sampleMutex);
    latestSample = sample;
    portEXIT_CRITICAL(&sampleMutex);

    if (millis() - lastLogAt >= 2000) {
      lastLogAt = millis();
      char readingText[80];
      char lastEchoText[24] = "none";
      if (sample.valid) {
        snprintf(readingText, sizeof(readingText), "Distance: %.1f cm | Water: %.1f cm",
                 sample.distanceMm / 10.0, sample.waterLevelMm / 10.0);
      } else {
        snprintf(readingText, sizeof(readingText), "No valid measurement");
      }
      if (lastEchoMm >= 0) {
        snprintf(lastEchoText, sizeof(lastEchoText), "%.1f cm", lastEchoMm / 10.0);
      }
      // One write keeps this diagnostic line together with other task logs.
      Serial.printf("[JSN-SR04T] %s | valid=%u/5 no_rise=%u no_fall=%u busy=%u near=%u far=%u last_echo=%s\n",
                    readingText, count, noRise, noFall, busy, tooNear, tooFar, lastEchoText);
    }

    // 100 ms > datasheet's 60 ms minimum and lets late echoes from far walls decay completely.
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

static void begin() {
  pinMode(kTrigPin, OUTPUT);
  digitalWrite(kTrigPin, LOW);
  // Keep ECHO as pure INPUT (not INPUT_PULLUP) so internal pull-up doesn't bias a voltage divider or hold ECHO HIGH.
  pinMode(kEchoPin, INPUT);
  attachInterrupt(digitalPinToInterrupt(kEchoPin), onEchoChange, CHANGE);
  if (xTaskCreate(sensorTask, "water-sensor", 4096, nullptr, 2, nullptr) != pdPASS) {
    detachInterrupt(digitalPinToInterrupt(kEchoPin));
    Serial.println("[JSN-SR04T] Cannot create sensor task; water remains invalid.");
    return;
  }
  Serial.printf("[JSN-SR04T] TRIG=GPIO%u ECHO=GPIO%u | Mount height: %.1f cm.\n",
                kTrigPin, kEchoPin, kMountHeightMm / 10.0);
}

} // namespace FloodWatchWater
