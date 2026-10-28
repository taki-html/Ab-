#include "IngestValidator.h"

#include "crc32.h"

#include <WiFi.h>
#include <cstring>

int IngestValidator::findDeviceSlot_(const char* id) {
  for (uint8_t i = 0; i < device_count_; i++) {
    if (device_ids_[i] == id) {
      return static_cast<int>(i);
    }
  }
  if (device_count_ >= 8) {
    return -1;
  }
  uint8_t idx = device_count_++;
  device_ids_[idx] = String(id);
  last_seq_by_device_[idx] = 0;
  return static_cast<int>(idx);
}

int IngestValidator::findExistingSlot_(const char* id) const {
  for (uint8_t i = 0; i < device_count_; i++) {
    if (device_ids_[i] == id) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

bool IngestValidator::uuidSeen_(const char* uuid) {
  for (uint8_t i = 0; i < DEDUP_RING_SIZE; i++) {
    if (uuid_ring_[i][0] != '\0' && strncmp(uuid_ring_[i], uuid, sizeof(uuid_ring_[0])) == 0) {
      return true;
    }
  }
  return false;
}

void IngestValidator::rememberUuid_(const char* uuid) {
  strncpy(uuid_ring_[ring_pos_], uuid, sizeof(uuid_ring_[0]) - 1);
  uuid_ring_[ring_pos_][sizeof(uuid_ring_[0]) - 1] = '\0';
  ring_pos_ = static_cast<uint8_t>((ring_pos_ + 1) % DEDUP_RING_SIZE);
}

void IngestValidator::commitIngest(const char* device_id, uint32_t seq, const char* uuid) {
  const int slot = findExistingSlot_(device_id);
  if (slot < 0 || !uuid) {
    return;
  }
  last_seq_by_device_[slot] = seq;
  rememberUuid_(uuid);
  Serial.printf("[VAL] Commit dev=%s seq=%u\n", device_id, static_cast<unsigned>(seq));
}

static void enrichDocRx_(JsonDocument& doc) {
  time_t now = 0;
  time(&now);
  doc["rx_unix"] = now;
  doc["rx_rssi_dbm"] = WiFi.RSSI();
}

IngestOutcome IngestValidator::validateAndNormalize(const String& body) {
  IngestOutcome out;

  if (body.length() == 0) {
    out.error = "corpo_vazio";
    return out;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body);
  if (err) {
    out.error = "json_invalido";
    return out;
  }

  if (doc["schema_version"].isNull() || doc["device_id"].isNull() || doc["event_uuid"].isNull()) {
    out.error = "campos_obrigatorios";
    return out;
  }

  const char* device_id = doc["device_id"].as<const char*>();
  const char* event_uuid = doc["event_uuid"].as<const char*>();
  uint32_t event_seq = doc["event_seq"] | 0;
  time_t unix_start = static_cast<time_t>(doc["unix_start"] | 0L);
  time_t unix_end = static_cast<time_t>(doc["unix_end"] | 0L);
  uint32_t duration_ms = doc["duration_ms"] | 0;
  uint32_t adc_min = doc["adc_min"] | 0;
  uint32_t adc_max = doc["adc_max"] | 0;
  uint32_t adc_mean = doc["adc_mean"] | 0;
  uint32_t sample_count = doc["sample_count"] | 0;
  uint32_t sent_crc = doc["integrity_crc32"] | 0;
  uint32_t tx_boot_id = doc["tx_boot_id"] | 0;

  if (!device_id || !event_uuid) {
    out.error = "ids_invalidos";
    return out;
  }

  out.device_id = device_id;
  out.event_uuid = event_uuid;
  out.event_seq = event_seq;

  if (uuidSeen_(event_uuid)) {
    enrichDocRx_(doc);
    out.normalized_json.clear();
    serializeJson(doc, out.normalized_json);
    out.accepted = true;
    out.duplicate = true;
    out.needs_commit = false;
    Serial.printf("[VAL] UUID já confirmado — reenvio idempotente ao PHP (%s)\n", event_uuid);
    return out;
  }

  String canonical;
  canonical.reserve(256);
  canonical += device_id;
  canonical += '|';
  canonical += String(event_seq);
  canonical += '|';
  canonical += String(static_cast<long>(unix_start));
  canonical += '|';
  canonical += String(static_cast<long>(unix_end));
  canonical += '|';
  canonical += String(duration_ms);
  canonical += '|';
  canonical += String(adc_min);
  canonical += '|';
  canonical += String(adc_max);
  canonical += '|';
  canonical += String(adc_mean);
  canonical += '|';
  canonical += String(sample_count);
  canonical += '|';
  canonical += event_uuid;
  canonical += '|';
  canonical += String(tx_boot_id);

  const uint32_t calc = crc32_compute_string(canonical);
  if (calc != sent_crc) {
    out.error = "crc_invalido";
    Serial.printf("[VAL] CRC falhou esp=%08lX obt=%08lX\n", static_cast<unsigned long>(sent_crc),
                  static_cast<unsigned long>(calc));
    return out;
  }

  int slot = findDeviceSlot_(device_id);
  if (slot < 0) {
    out.error = "limite_dispositivos_rx";
    return out;
  }

  if (!boot_init_[slot]) {
    boot_init_[slot] = true;
    boot_last_[slot] = tx_boot_id;
  } else if (tx_boot_id != boot_last_[slot]) {
    last_seq_by_device_[slot] = 0;
    boot_last_[slot] = tx_boot_id;
    Serial.printf("[VAL] Nova sessão TX boot=%08lX — sequência reiniciada.\n",
                  static_cast<unsigned long>(tx_boot_id));
  }

  if (event_seq <= last_seq_by_device_[slot]) {
    out.error = "sequencia_fora_de_ordem";
    Serial.printf("[VAL] Seq inválida dev=%s seq=%u last=%u\n", device_id,
                  static_cast<unsigned>(event_seq),
                  static_cast<unsigned>(last_seq_by_device_[slot]));
    return out;
  }

  enrichDocRx_(doc);
  out.normalized_json.clear();
  serializeJson(doc, out.normalized_json);
  out.accepted = true;
  out.duplicate = false;
  out.needs_commit = true;

  Serial.printf("[VAL] Pré-OK dev=%s seq=%u (commit após PHP)\n", device_id,
                static_cast<unsigned>(event_seq));
  return out;
}
