/**
 * Valida integridade (CRC32), ordem lógica (sequência) e duplicidade (UUID).
 * UUID/sequência só são "confirmados" após sucesso do PHP (ver commitIngest).
 */
#pragma once

#include "config.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <stdint.h>

struct IngestOutcome {
  bool accepted{false};
  bool duplicate{false};
  /** Se true, após PHP OK deve chamar commitIngest para liberar retentativas coerentes. */
  bool needs_commit{false};
  String error;
  String normalized_json;
  String device_id;
  String event_uuid;
  uint32_t event_seq{0};
};

class IngestValidator {
 public:
  IngestOutcome validateAndNormalize(const String& body);
  /** Chamar somente depois de gravar com sucesso no backend (evita ACK falso em falha PHP). */
  void commitIngest(const char* device_id, uint32_t seq, const char* uuid);

 private:
  uint32_t last_seq_by_device_[8]{};
  uint32_t boot_last_[8]{};
  bool boot_init_[8]{false};
  String device_ids_[8];
  uint8_t device_count_{0};

  char uuid_ring_[DEDUP_RING_SIZE][96];
  uint8_t ring_pos_{0};

  int findDeviceSlot_(const char* id);
  int findExistingSlot_(const char* id) const;
  bool uuidSeen_(const char* uuid);
  void rememberUuid_(const char* uuid);
};
