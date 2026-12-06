#pragma once

// Keep this header identical in common/ and both sketch directories.
// Local copies let Arduino IDE build each sketch without sibling folders.

#include <stdint.h>
#include <string.h>

namespace FloodWatchNow {

constexpr uint8_t kVersion = 1;
constexpr uint8_t kDemoFlag = 0x01;
constexpr uint8_t kInvalidFlag = 0x02;
constexpr int32_t kInvalidWaterLevelMm = -1;
constexpr uint32_t kBroadcastIntervalMs = 500;

// Wire format: 20 bytes, little-endian on both ESP32 and ESP8266.
// No credentials, pairing, or encryption. Source is identified by sender MAC.
struct __attribute__((packed)) WaterPacket {
  uint8_t magic[4]; // "FWLV"
  uint8_t version;
  uint8_t flags;    // Bit 0: demo. Bit 1: invalid measurement; waterLevelMm = -1.
  uint16_t reserved;
  int32_t waterLevelMm;
  uint32_t sequence;
  uint32_t uptimeMs;
};

static_assert(sizeof(WaterPacket) == 20, "ESP-NOW wire format must be 20 bytes");

inline bool decode(const uint8_t *data, size_t length, WaterPacket &packet) {
  if (data == nullptr || length != sizeof(WaterPacket)) return false;
  memcpy(&packet, data, sizeof(packet));
  return memcmp(packet.magic, "FWLV", 4) == 0 &&
         packet.version == kVersion && packet.reserved == 0 &&
         (packet.flags & ~(kDemoFlag | kInvalidFlag)) == 0;
}

} // namespace FloodWatchNow
