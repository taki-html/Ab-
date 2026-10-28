/**
 * ESP32 TRANSMISSOR — KY-037, detecção de evento sonoro, resumo estatístico, HTTP JSON.
 *
 * Média usada: média aritmética de todas as leituras ADC coletadas no intervalo do evento
 * (uma amostra a cada SAMPLE_INTERVAL_MS enquanto o evento está ativo).
 */

#include "EventDetector.h"
#include "NetworkSender.h"
#include "config.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copie secrets.example.h para secrets.h"
#endif

#include <Arduino.h>
#include <WiFi.h>
#include <esp_random.h>
#include <time.h>

namespace {

constexpr size_t kPendingCap = 10;
SoundEventRecord g_pending[kPendingCap];
size_t g_pending_count = 0;

EventDetector g_detector;
NetworkSender g_net;

void syncTimeNtp() {
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER);
  Serial.print(F("[NTP] Aguardando horário..."));
  for (int i = 0; i < 40; i++) {
    time_t now = 0;
    time(&now);
    if (now > 1700000000) {
      Serial.println(F(" OK."));
      return;
    }
    delay(500);
    Serial.print('.');
  }
  Serial.println(F(" (timeout — timestamps podem ficar incorretos até sincronizar)"));
}

bool enqueuePending(const SoundEventRecord& ev) {
  if (g_pending_count >= kPendingCap) {
    Serial.println(F("[Q] Fila cheia — evento descartado (aumente kPendingCap ou taxa de envio)."));
    return false;
  }
  g_pending[g_pending_count++] = ev;
  return true;
}

bool dequeueHead() {
  if (g_pending_count == 0) return false;
  for (size_t i = 1; i < g_pending_count; i++) {
    g_pending[i - 1] = g_pending[i];
  }
  g_pending_count--;
  return true;
}

void flushQueue() {
  while (g_pending_count > 0) {
    SoundEventRecord& head = g_pending[0];
    int http_code = -1;
    String body;
    bool ok = g_net.sendEvent(head, &http_code, &body);
    if (ok) {
      Serial.printf("[Q] Enviado seq=%u (fila restante %u)\n", static_cast<unsigned>(head.event_seq),
                    static_cast<unsigned>(g_pending_count - 1));
      dequeueHead();
    } else {
      Serial.printf("[Q] Falha envio seq=%u HTTP=%d — tentando novamente no próximo loop\n",
                    static_cast<unsigned>(head.event_seq), http_code);
      break;
    }
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println(F("=== TX KY-037 — transmissor de eventos sonoros ==="));
  Serial.printf("DEVICE_ID=%s receptor=%s:%u\n", DEVICE_ID, RECEIVER_HOST, RECEIVER_PORT);

  g_detector.begin();
  g_net.begin();
  const uint32_t boot_id = static_cast<uint32_t>(esp_random() ^ millis());
  g_net.setBootSessionId(boot_id);
  Serial.printf("[SYS] tx_boot_id=%08lX\n", static_cast<unsigned long>(boot_id));
  syncTimeNtp();
}

void loop() {
  SoundEventRecord ready{};
  if (g_detector.poll(&ready)) {
    if (!enqueuePending(ready)) {
      // Último recurso: tenta envio direto bloqueante
      int c = -1;
      String b;
      g_net.sendEvent(ready, &c, &b);
    }
  }
  flushQueue();
}
