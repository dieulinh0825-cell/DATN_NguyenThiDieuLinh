#pragma once

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <espnow.h>
extern "C" {
#include <user_interface.h>
}
#include "espnow_water_packet.h"
#include "dfplayer_alert.h"

namespace FloodWatchReceiver {

// Dwell longer than one broadcast period so discovery does not skip packets.
constexpr uint32_t kChannelDwellMs = 700;
constexpr uint32_t kSignalTimeoutMs = 3000;
constexpr uint8_t kLastChannel = 13; // 2.4 GHz channels used in Vietnam.
static bool ready = false;
static bool locked = false;
static uint8_t channel = 1;
static uint32_t lastHopAt = 0;
static uint32_t lastReceivedAt = 0;
static volatile bool packetPending = false;
static FloodWatchNow::WaterPacket pendingPacket;
static uint8_t pendingMac[6];
static uint32_t pendingReceivedAt = 0;

static void onReceive(uint8_t *mac, uint8_t *data, uint8_t length) {
  FloodWatchNow::WaterPacket packet;
  if (mac == nullptr || !FloodWatchNow::decode(data, length, packet)) return;
  // ESP8266 runs the callback cooperatively on one core. No print/delay here.
  pendingPacket = packet;
  memcpy(pendingMac, mac, sizeof(pendingMac));
  pendingReceivedAt = millis();
  packetPending = true;
}

static void begin() {
  Serial.begin(115200);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(); // Receiver does not join an AP or need its credentials.
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  if (!wifi_set_channel(channel) || esp_now_init() != 0) {
    Serial.println("[ESP-NOW] Receiver init failed.");
    return;
  }
  if (esp_now_set_self_role(ESP_NOW_ROLE_COMBO) != 0 ||
      esp_now_register_recv_cb(onReceive) != 0) {
    Serial.println("[ESP-NOW] Receiver callback setup failed.");
    esp_now_deinit();
    return;
  }
  lastHopAt = millis();
  ready = true;
  FloodWatchAudio::begin();
  Serial.println("[ESP-NOW] Scanning channels 1-13 for FloodWatch broadcasts...");
}

static void poll() {
  if (!ready) {
    delay(1);
    return;
  }

  FloodWatchNow::WaterPacket packet;
  uint8_t senderMac[6];
  uint32_t receivedAt = 0;
  noInterrupts();
  const bool received = packetPending;
  if (received) {
    packet = pendingPacket;
    memcpy(senderMac, pendingMac, sizeof(senderMac));
    receivedAt = pendingReceivedAt;
    packetPending = false;
  }
  interrupts();

  if (received) {
    lastReceivedAt = receivedAt;
    if (!locked) {
      locked = true;
      Serial.printf("[ESP-NOW] Found station on channel %u.\n", channel);
    }
    if ((packet.flags & FloodWatchNow::kInvalidFlag) || packet.waterLevelMm < 0) {
      Serial.printf("[ESP-NOW] %02X:%02X:%02X:%02X:%02X:%02X | water: UNAVAILABLE | seq: %lu | SENSOR INVALID\n",
                    senderMac[0], senderMac[1], senderMac[2],
                    senderMac[3], senderMac[4], senderMac[5],
                    static_cast<unsigned long>(packet.sequence));
    } else {
      Serial.printf("[ESP-NOW] %02X:%02X:%02X:%02X:%02X:%02X | water: %.1f cm | seq: %lu | %s\n",
                  senderMac[0], senderMac[1], senderMac[2],
                  senderMac[3], senderMac[4], senderMac[5],
                  packet.waterLevelMm / 10.0,
                  static_cast<unsigned long>(packet.sequence),
                  (packet.flags & FloodWatchNow::kDemoFlag) ? "DEMO" : "SENSOR");
      FloodWatchAudio::updateWaterLevel(packet.waterLevelMm);
    }
  }

  const uint32_t now = millis();
  if (locked && now - lastReceivedAt >= kSignalTimeoutMs) {
    locked = false;
    FloodWatchAudio::resetAlert();
    Serial.println("[ESP-NOW] Signal lost; water data is stale. Scanning again...");
  }
  FloodWatchAudio::tick();
  if (!locked && now - lastHopAt >= kChannelDwellMs) {
    const uint8_t nextChannel = channel >= kLastChannel ? 1 : channel + 1;
    if (wifi_set_channel(nextChannel)) channel = nextChannel;
    lastHopAt = now;
  }
  delay(1); // Service Wi-Fi and watchdog while waiting for the next packet.
}

} // namespace FloodWatchReceiver
