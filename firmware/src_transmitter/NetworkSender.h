/**
 * Wi-Fi + HTTP POST JSON para o ESP32 receptor, com retentativas e backoff.
 */
#pragma once

#include "EventTypes.h"
#include <Arduino.h>

class NetworkSender {
 public:
  void begin();
  void setBootSessionId(uint32_t id);
  /** Envia um evento; retorna true se o receptor respondeu HTTP 200 e ACK JSON ok. */
  bool sendEvent(const SoundEventRecord& ev, int* out_http_code, String* out_body);

 private:
  bool wifiEnsureConnected_();
};
