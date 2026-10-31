#pragma once
#include <Arduino.h>
#include <stddef.h>
#include "Crc32.h"

namespace NgProto {
// Firmware V8.1 usa protocolo binario V9 para impedir que um firmware V8
// interprete estruturas novas com layout diferente.
static constexpr uint32_t MAGIC = 0x4E474C39u; // "NGL9"
static constexpr uint8_t VERSION = 9;
static constexpr uint8_t NODE_NOISE = 1;
static constexpr uint8_t NODE_VIBRATION = 2;
static constexpr uint8_t NODE_GATEWAY = 100;

enum PacketType : uint8_t {
  PKT_NOISE = 1,
  PKT_VIBRATION = 2,
  PKT_ACK = 0xA0
};

enum NoiseLimitStatus : uint8_t {
  NOISE_OK = 0,
  NOISE_ATTENTION = 1,
  NOISE_DOSE_EXCEEDED = 2,
  NOISE_CRITICAL_115 = 3,
  NOISE_NOT_CALIBRATED = 4
};

enum ProtectionStatus : uint8_t {
  PROT_NOT_REQUIRED_BY_85 = 0,
  PROT_SELECT_EPI = 1,
  PROT_CONFIGURED_OK = 2,
  PROT_CONFIGURED_INSUFFICIENT = 3,
  PROT_CRITICAL = 4,
  PROT_NOT_CALIBRATED = 5
};

enum VibrationStatus : uint8_t {
  VIB_NO_BASELINE = 0,
  VIB_NORMAL = 1,
  VIB_ATTENTION = 2,
  VIB_ANOMALY = 3
};

struct __attribute__((packed)) PacketHeader {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t source;
  uint8_t destination;
  uint16_t payload_size;
  uint64_t boot_id;
  uint32_t seq;
};

static constexpr uint8_t NOISE_BANDS = 8;
static constexpr uint8_t VIB_BANDS = 6;

struct __attribute__((packed)) NoisePayload {
  uint32_t shift_id; // YYYYMMDDT; 0 enquanto o gateway ainda nao confirmou o turno
  int16_t dba_slow_x10;
  int16_t laeq_shift_x10;
  int16_t dba_max_x10;
  uint32_t dominant_hz_x10;
  uint32_t dose_pct_x100;
  uint16_t max_exposure_minutes;
  uint16_t remaining_minutes;
  int16_t required_nrrsf_x10;
  int16_t configured_nrrsf_x10;
  int16_t protected_dba_x10;
  uint8_t limit_status;
  uint8_t protection_status;
  uint8_t user_calibrated;
  uint8_t area_id;
  uint16_t band_pct_x100[NOISE_BANDS];
};

struct __attribute__((packed)) NoisePacket {
  PacketHeader h;
  NoisePayload p;
  uint32_t crc32;
};

struct __attribute__((packed)) VibrationPayload {
  int32_t rms_x_mg;
  int32_t rms_y_mg;
  int32_t rms_z_mg;
  int32_t rms_vector_mg;
  int32_t peak_mg;
  uint32_t velocity_rms_mm_s_x100;
  uint32_t displacement_rms_um_x100;
  uint32_t dominant_hz_x100;
  uint32_t peak2_hz_x100;
  uint32_t peak3_hz_x100;
  uint32_t dominant_rpm;
  uint16_t crest_factor_x100;
  int16_t ambient_temp_c_x100;
  uint32_t pressure_pa;
  uint8_t dominant_axis;
  uint8_t condition_status;
  uint8_t environment_valid;
  uint8_t machine_id;
  uint16_t band_pct_x100[VIB_BANDS];
};

struct __attribute__((packed)) VibrationPacket {
  PacketHeader h;
  VibrationPayload p;
  uint32_t crc32;
};

struct __attribute__((packed)) AckPayload {
  uint64_t acked_boot_id;
  uint32_t acked_seq;
  uint32_t current_shift_id;
  uint8_t acked_type;
  int16_t rssi_dbm;
  int16_t snr_x10;
};

struct __attribute__((packed)) AckPacket {
  PacketHeader h;
  AckPayload p;
  uint32_t crc32;
};

template <typename T>
inline uint32_t packetCrc(const T& pkt) {
  return ngCrc32(reinterpret_cast<const uint8_t*>(&pkt), offsetof(T, crc32));
}

template <typename T>
inline bool packetValid(const T& pkt) {
  return pkt.h.magic == MAGIC && pkt.h.version == VERSION && pkt.crc32 == packetCrc(pkt);
}

inline bool headerMatches(const PacketHeader& h, uint8_t expectedType, uint16_t expectedPayloadSize) {
  return h.magic == MAGIC && h.version == VERSION && h.type == expectedType && h.payload_size == expectedPayloadSize;
}

static_assert(sizeof(NoisePacket) < 255, "NoisePacket excede limite LoRa");
static_assert(sizeof(VibrationPacket) < 255, "VibrationPacket excede limite LoRa");
static_assert(sizeof(AckPacket) < 255, "AckPacket excede limite LoRa");

inline const char* noiseStatusName(uint8_t s) {
  switch (s) {
    case NOISE_OK: return "OK";
    case NOISE_ATTENTION: return "ATENCAO";
    case NOISE_DOSE_EXCEEDED: return "DOSE_EXCEDIDA";
    case NOISE_CRITICAL_115: return "CRITICO_115";
    default: return "NAO_CALIBRADO";
  }
}

inline const char* protectionStatusName(uint8_t s) {
  switch (s) {
    case PROT_NOT_REQUIRED_BY_85: return "SEM_INDICACAO_85";
    case PROT_SELECT_EPI: return "SELECIONAR_EPI";
    case PROT_CONFIGURED_OK: return "EPI_OK";
    case PROT_CONFIGURED_INSUFFICIENT: return "EPI_INSUFICIENTE";
    case PROT_CRITICAL: return "CRITICO";
    default: return "NAO_CALIBRADO";
  }
}

inline const char* vibrationStatusName(uint8_t s) {
  switch (s) {
    case VIB_NORMAL: return "NORMAL";
    case VIB_ATTENTION: return "ATENCAO";
    case VIB_ANOMALY: return "ANOMALIA";
    default: return "SEM_BASELINE";
  }
}
} // namespace NgProto
