#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_idf_version.h>
#include <atomic>
#include "espnow_water_packet.h"
#include "jsn_sr04t_water.h"

namespace FloodWatchSender {

static const uint8_t kBroadcastMac[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
static std::atomic<bool> sendPending{false};

// ESP-IDF 5.5 changed the first argument from a MAC address to TX info.
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
static void onSent(const esp_now_send_info_t *, esp_now_send_status_t) {
#else
static void onSent(const uint8_t *, esp_now_send_status_t) {
#endif
  sendPending.store(false);
}

static void broadcastTask(void *) {
  uint32_t sequence = 0;
  uint32_t lastErrorLog = 0;
  for (;;) {
    // Keep at most one send outstanding; the Wi-Fi callback releases it.
    if (!sendPending.exchange(true)) {
      const FloodWatchWater::Sample water = FloodWatchWater::read();
      FloodWatchNow::WaterPacket packet = {
        {'F', 'W', 'L', 'V'}, FloodWatchNow::kVersion,
        static_cast<uint8_t>(water.valid ? 0 : FloodWatchNow::kInvalidFlag), 0,
        water.valid ? water.waterLevelMm : FloodWatchNow::kInvalidWaterLevelMm,
        sequence++, millis()
      };
      const esp_err_t result = esp_now_send(
        kBroadcastMac, reinterpret_cast<const uint8_t *>(&packet), sizeof(packet));
      if (result != ESP_OK) {
        sendPending.store(false);
        if (millis() - lastErrorLog >= 5000) {
          lastErrorLog = millis();
          Serial.printf("[ESP-NOW] Send error: %d\n", result);
        }
      }
    }
    // Independent of blocking HTTPS/authentication in the existing loop().
    vTaskDelay(pdMS_TO_TICKS(FloodWatchNow::kBroadcastIntervalMs));
  }
}

static void begin() {
  // Do not force a channel: ESP-NOW follows the existing Wi-Fi connection.
  if (!WiFi.mode(WIFI_STA)) {
    Serial.println("[ESP-NOW] Cannot start Wi-Fi station.");
    return;
  }
  esp_err_t result = esp_now_init();
  if (result != ESP_OK) {
    Serial.printf("[ESP-NOW] Init error: %d\n", result);
    return;
  }

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, kBroadcastMac, sizeof(kBroadcastMac));
  peer.channel = 0; // Current Wi-Fi channel, including after AP reconnects.
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  result = esp_now_add_peer(&peer);
  if (result == ESP_OK) result = esp_now_register_send_cb(onSent);
  if (result != ESP_OK) {
    Serial.printf("[ESP-NOW] Broadcast setup error: %d\n", result);
    esp_now_deinit();
    return;
  }
  if (xTaskCreate(broadcastTask, "water-broadcast", 3072, nullptr, 1, nullptr) != pdPASS) {
    Serial.println("[ESP-NOW] Cannot create broadcast task.");
    esp_now_deinit();
    return;
  }
  Serial.println("[ESP-NOW] Open broadcast every 500 ms | source: JSN-SR04T.");
}

} // namespace FloodWatchSender
