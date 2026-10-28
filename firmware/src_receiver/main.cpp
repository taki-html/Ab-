/**
 * ESP32 RECEPTOR — recebe JSON do transmissor, valida CRC/sequência/duplicidade,
 * encaminha ao PHP/MySQL e devolve ACK HTTP ao TX.
 */

#include "IngestValidator.h"
#include "PhpForwarder.h"
#include "config.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copie secrets.example.h para secrets.h"
#endif

#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>
#include <time.h>

namespace {

WebServer server(HTTP_LISTEN_PORT);
IngestValidator g_validator;
PhpForwarder g_php;

void syncTimeNtp() {
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER);
  Serial.print(F("[NTP] Sincronizando..."));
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
  Serial.println(F(" (timeout)"));
}

/**
 * Lê corpo bruto do POST (ESP32 WebServer nem sempre preenche arg("plain") para JSON).
 * Se Content-Length vier 0, ainda tenta ler bytes disponíveis (alguns clientes omitem o cabeçalho).
 */
String readHttpBody(WebServer& srv) {
  if (srv.hasArg("plain")) {
    return srv.arg("plain");
  }
  String body;
  WiFiClient& client = srv.client();
  size_t len = srv.contentLength();

  if (len > MAX_BODY_BYTES) {
    Serial.printf("[HTTP] Body grande demais: %u\n", static_cast<unsigned>(len));
    return body;
  }

  if (len > 0) {
    body.reserve(len);
    const uint32_t t0 = millis();
    while (body.length() < len && client.connected() && (millis() - t0 < 8000u)) {
      while (client.available() && body.length() < len) {
        body += static_cast<char>(client.read());
      }
      delay(1);
    }
    return body;
  }

  /* Content-Length ausente ou zero: lê até esgotar ou timeout (JSON pequeno). */
  body.reserve(512);
  const uint32_t t0 = millis();
  while (client.connected() && body.length() < MAX_BODY_BYTES && (millis() - t0 < 4000u)) {
    while (client.available() && body.length() < MAX_BODY_BYTES) {
      body += static_cast<char>(client.read());
    }
    if (!client.available()) {
      delay(3);
      if (!client.available()) {
        break;
      }
    }
  }
  return body;
}

void handleHealth() {
  server.send(200, "application/json", "{\"ok\":true,\"role\":\"receiver\"}");
}

void handleEventPost() {
  const String body = readHttpBody(server);
  if (body.length() == 0) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"empty_body\"}");
    return;
  }

  IngestOutcome ing = g_validator.validateAndNormalize(body);
  if (!ing.accepted) {
    String err = String("{\"ok\":false,\"error\":\"") + ing.error + "\"}";
    int code = (ing.error == "crc_invalido") ? 400 : 422;
    server.send(code, "application/json", err);
    return;
  }

  int php_code = -1;
  String php_resp;
  const bool php_ok = g_php.postIngest(ing.normalized_json, &php_code, &php_resp);

  if (!php_ok) {
    server.send(503, "application/json", "{\"ok\":false,\"error\":\"php_forward_failed\"}");
    return;
  }

  if (ing.needs_commit) {
    g_validator.commitIngest(ing.device_id.c_str(), ing.event_seq, ing.event_uuid.c_str());
  }

  String ack = "{\"ok\":true,\"duplicate\":";
  ack += ing.duplicate ? "true" : "false";
  ack += ",\"php_http\":";
  ack += String(php_code);
  ack += "}";
  server.send(200, "application/json", ack);
}

void connectWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  Serial.printf("[NET] Conectando %s ...\n", WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 25000) {
    delay(400);
    Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("[NET] Falha Wi-Fi — reinicie."));
    delay(5000);
    ESP.restart();
  }
  Serial.printf("[NET] IP %s\n", WiFi.localIP().toString().c_str());
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println(F("=== RX — receptor de eventos sonoros ==="));

  connectWifi();
  syncTimeNtp();

  server.on("/api/v1/event", HTTP_POST, handleEventPost);
  server.on("/health", HTTP_GET, handleHealth);
  server.begin();

  Serial.printf("[HTTP] Escutando porta %u\n", static_cast<unsigned>(HTTP_LISTEN_PORT));
  Serial.printf("[HTTP] Endpoint POST http://%s/api/v1/event\n", WiFi.localIP().toString().c_str());
}

void loop() {
  server.handleClient();
  yield();
}
