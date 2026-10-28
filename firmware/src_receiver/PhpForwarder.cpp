#include "PhpForwarder.h"

#include "config.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "secrets.h obrigatório no receptor."
#endif

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>

bool PhpForwarder::postIngest(const String& jsonBody, int* out_http_code, String* out_resp) {
  if (out_http_code) *out_http_code = -1;
  if (out_resp) out_resp->clear();

  if (WiFi.status() != WL_CONNECTED) {
    return false;
  }

  HTTPClient http;
  http.setTimeout(PHP_HTTP_TIMEOUT_MS);
  http.begin(PHP_INGEST_URL);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Api-Token", PHP_API_TOKEN);

  int code = http.POST(jsonBody);
  if (out_http_code) *out_http_code = code;

  String resp;
  if (code > 0) {
    resp = http.getString();
  }
  http.end();

  if (out_resp) *out_resp = resp;

  if (code != 200) {
    Serial.printf("[PHP] HTTP %d\n", code);
    return false;
  }

  JsonDocument ack;
  if (deserializeJson(ack, resp)) {
    Serial.println(F("[PHP] Resposta não JSON."));
    return false;
  }

  if (ack["ok"] != true) {
    Serial.printf("[PHP] Backend recusou: %s\n", resp.c_str());
    return false;
  }

  Serial.println(F("[PHP] OK (gravado ou duplicata idempotente)."));
  return true;
}
