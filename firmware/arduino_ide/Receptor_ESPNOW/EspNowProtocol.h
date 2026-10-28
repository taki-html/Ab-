#pragma once

#include <Arduino.h>

namespace NoiseGuardProtocol {

static constexpr uint32_t MAGIC = 0x4E475633u;  // "NGV3"
static constexpr uint8_t VERSION = 3;

enum class PacketType : uint8_t {
  Event = 1,
  Ack = 2,
  TimeRequest = 3,
  TimeSync = 4,
};

enum class AckStatus : uint8_t {
  Queued = 1,
  Duplicate = 2,
  QueueFull = 3,
  Invalid = 4,
};

struct __attribute__((packed)) EventPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint16_t payload_size;
  uint32_t network_id;
  uint32_t tx_boot_id;
  uint32_t event_seq;
  uint32_t unix_start;
  uint32_t unix_end;
  uint32_t duration_ms;
  uint32_t rms_min;
  uint32_t rms_max;
  uint32_t rms_mean;
  uint32_t sample_count;
  uint32_t event_crc32;
  float est_db_mean;
  char device_id[32];
  char event_uuid[64];
  uint32_t packet_crc32;
};

struct __attribute__((packed)) AckPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t status;
  uint8_t reserved;
  uint32_t network_id;
  uint32_t tx_boot_id;
  uint32_t event_seq;
  uint32_t rx_unix;
  int16_t radio_rssi_dbm;
  uint16_t queue_depth;
  uint32_t packet_crc32;
};

struct __attribute__((packed)) TimeRequestPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint16_t reserved;
  uint32_t network_id;
  uint32_t tx_boot_id;
  uint32_t packet_crc32;
};

struct __attribute__((packed)) TimeSyncPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint16_t reserved;
  uint32_t network_id;
  uint32_t tx_boot_id;
  uint32_t rx_unix;
  uint32_t packet_crc32;
};

static_assert(sizeof(EventPacket) < 200, "EventPacket deve ficar bem abaixo do limite do ESP-NOW");

inline uint32_t crc32Bytes(const uint8_t* data, size_t len) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) {
      const uint32_t mask = -(crc & 1u);
      crc = (crc >> 1) ^ (0xEDB88320u & mask);
    }
  }
  return ~crc;
}

template <typename T>
inline uint32_t packetCrc(const T& packet) {
  return crc32Bytes(reinterpret_cast<const uint8_t*>(&packet), sizeof(T) - sizeof(uint32_t));
}

inline bool headerIsValid(uint32_t magic, uint8_t version, uint32_t network_id, uint32_t expected_network_id) {
  return magic == MAGIC && version == VERSION && network_id == expected_network_id;
}

}  // namespace NoiseGuardProtocol
