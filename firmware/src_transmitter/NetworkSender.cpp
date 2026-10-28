#include "NetworkSender.h"

#include "config.h"
#include "crc32.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "secrets.h obrigatório."
#endif

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>

static uint32_t s_tx_boot_id = 0;

void NetworkSender::begin() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
}

void NetworkSender::setBootSessionId(uint32_t id) {
  s_tx_boot_id = id;
}

bool NetworkSender::wifiEnsureConnected_() {
  if (WiFi.status() == WL_CONNECTED) {
    return true;
  }
  Serial.printf("[NET] Conectando Wi-Fi SSID=%s ...\n", WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(300);
    Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("[NET] Falha Wi-Fi."));
    return false;
  }
  Serial.printf("[NET] IP %s RSSI %d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  return true;
}

static String buildCanonicalIntegrity_(const SoundEventRecord& ev, uint32_t adc_mean) {
  String s;
  s.reserve(256);
  s += DEVICE_ID;
  s += '|';
  s += String(ev.event_seq);
  s += '|';
  s += String(static_cast<long>(ev.unix_start));
  s += '|';
  s += String(static_cast<long>(ev.unix_end));
  s += '|';
  s += String(ev.duration_ms);
  s += '|';
  s += String(ev.adc_min);
  s += '|';
  s += String(ev.adc_max);
  s += '|';
  s += String(adc_mean);
  s += '|';
  s += String(ev.sample_count);
  s += '|';
  s += ev.event_uuid;
  s += '|';
  s += String(s_tx_boot_id);
  return s;
}

bool NetworkSender::sendEvent(const SoundEventRecord& ev, int* out_http_code, String* out_body) {
  if (out_http_code) *out_http_code = -1;
  if (out_body) out_body->clear();

  if (!wifiEnsureConnected_()) {
    return false;
  }

  const uint32_t adc_mean =
      ev.sample_count ? static_cast<uint32_t>(ev.adc_sum / ev.sample_count) : 0;
  const String canonical = buildCanonicalIntegrity_(ev, adc_mean);
  const uint32_t icrc = crc32_compute_string(canonical);

  float est_db_mean = 0.0f;
  if (DB_LINEAR_SLOPE != 0.0f || DB_LINEAR_OFFSET != 0.0f) {
    est_db_mean = static_cast<float>(adc_mean) * DB_LINEAR_SLOPE + DB_LINEAR_OFFSET;
  }

  JsonDocument doc;
  doc["schema_version"] = 1;
  doc["tx_boot_id"] = s_tx_boot_id;
  doc["device_id"] = DEVICE_ID;
  doc["role"] = "transmitter";
  doc["event_uuid"] = ev.event_uuid;
  doc["event_seq"] = ev.event_seq;
  doc["unix_start"] = ev.unix_start;
  doc["unix_end"] = ev.unix_end;
  doc["duration_ms"] = ev.duration_ms;
  doc["adc_min"] = ev.adc_min;
  doc["adc_max"] = ev.adc_max;
  /** Média aritmética simples: soma de todas as amostras / quantidade de amostras no evento. */
  doc["adc_mean"] = adc_mean;
  doc["sample_count"] = ev.sample_count;
  doc["digital_support_hit"] = ev.digital_hit;
  doc["integrity_crc32"] = icrc;
  doc["tx_rssi_dbm"] = WiFi.RSSI();
  if (DB_LINEAR_SLOPE != 0.0f || DB_LINEAR_OFFSET != 0.0f) {
    doc["est_db_mean_calibrated"] = est_db_mean;
  }

  String body;
  serializeJson(doc, body);

  String url = String("http://") + RECEIVER_HOST + ":" + String(RECEIVER_PORT) + "/api/v1/event";

  bool ok_final = false;
  uint32_t backoff = HTTP_RETRY_BACKOFF_MS;

  for (int attempt = 0; attempt < HTTP_SEND_RETRIES; attempt++) {
    HTTPClient http;
    http.setTimeout(HTTP_POST_TIMEOUT_MS);
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-Device-Id", DEVICE_ID);

    int code = http.POST(body);
    if (out_http_code) *out_http_code = code;

    String resp;
    if (code > 0) {
      resp = http.getString();
    }
    http.end();

    if (out_body) *out_body = resp;

    if (code == 200 && resp.length() > 0) {
      JsonDocument ack;
      DeserializationError err = deserializeJson(ack, resp);
      if (!err && ack["ok"] == true) {
        Serial.println(F("[NET] ACK recebido do receptor."));
        ok_final = true;
        break;
      }
      Serial.printf("[NET] HTTP 200 mas ACK inválido: %s\n", resp.c_str());
    } else {
      Serial.printf("[NET] Falha HTTP code=%d tentativa %d/%d\n", code, attempt + 1,
                    HTTP_SEND_RETRIES);
    }

    delay(backoff);
    {
      uint32_t nb = backoff * 2u;
      backoff = (nb > 8000u) ? 8000u : nb;
    }
    wifiEnsureConnected_();
  }

  return ok_final;
}
