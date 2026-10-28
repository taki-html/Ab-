/**
 * CRC-32 (IEEE / Ethernet polinomial) para integridade do payload lógico.
 */
#pragma once

#include <Arduino.h>
#include <stdint.h>

inline uint32_t crc32_compute(const uint8_t* data, size_t len) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int k = 0; k < 8; k++) {
      uint32_t mask = -(crc & 1u);
      crc = (crc >> 1) ^ (0xEDB88320u & mask);
    }
  }
  return ~crc;
}

inline uint32_t crc32_compute_string(const String& s) {
  return crc32_compute(reinterpret_cast<const uint8_t*>(s.c_str()), s.length());
}
