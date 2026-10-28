/**
 * ESP32 RECEPTOR — recebe JSON do transmissor e envia ao PHP/MySQL.
 *
 * Este receptor espera receber do transmissor um JSON assim:
 *
 * {
 *   "id_maquina": 1,
 *   "status_ligado": 1,
 *   "valor_db": 80,
 *   "id_modelo": 1,
 *   "data_hora": "2026-05-09 15:30:00"
 * }
 *
 * Depois ele encaminha exatamente esses dados para o PHP.
 *
 * Biblioteca necessária:
 * - ArduinoJson 7.x
 */

// =============================================================================
// CONFIGURE AQUI
// =============================================================================
#define WIFI_SSID "MERCUSYS_B837"
#define WIFI_PASS ""

#define HTTP_LISTEN_PORT 80

/*
 * Coloque aqui o link real do seu endpoint PHP.
 * Exemplo:
 * #define PHP_INGEST_URL "https://seu-projeto.up.railway.app/ingest.php"
 */
#define PHP_INGEST_URL "https://SEU_APP_RAILWAY.up.railway.app/ingest.php"

#define PHP_API_TOKEN "TOKEN_RAILWAY_ESP32_2026"

#define NTP_SERVER "pool.ntp.org"
#define GMT_OFFSET_SEC (-3 * 3600)
#define DAYLIGHT_OFFSET_SEC 0

#define MAX_BODY_BYTES 4096
#define PHP_HTTP_TIMEOUT_MS 15000

// =============================================================================
// BIBLIOTECAS
// =============================================================================
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>

// =============================================================================
// SERVIDOR HTTP
// =============================================================================
static WebServer server(HTTP_LISTEN_PORT);

// =============================================================================
// FORMATAR DATA E HORA PARA MYSQL
// =============================================================================
static String formatDateTimeMysql(time_t timestamp) {
  if (timestamp <= 0) {
    time(&timestamp);
  }

  struct tm timeinfo;
  localtime_r(&timestamp, &timeinfo);

  char buffer[24];

  snprintf(
    buffer,
    sizeof(buffer),
    "%04d-%02d-%02d %02d:%02d:%02d",
    timeinfo.tm_year + 1900,
    timeinfo.tm_mon + 1,
    timeinfo.tm_mday,
    timeinfo.tm_hour,
    timeinfo.tm_min,
    timeinfo.tm_sec
  );

  return String(buffer);
}

// =============================================================================
// SINCRONIZAR HORÁRIO
// =============================================================================
static void syncTimeNtp() {
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER);

  Serial.print(F("[NTP] Sincronizando horario"));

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

  Serial.println(F(" timeout."));
}

// =============================================================================
// CONECTAR NO WI-FI ABERTO
// =============================================================================
static void connectWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);

  Serial.printf("[NET] Conectando ao Wi-Fi aberto: %s\n", WIFI_SSID);

  /*
   * Como a rede MERCUSYS_B837 nao tem senha,
   * usamos WiFi.begin apenas com o SSID.
   */
  WiFi.begin(WIFI_SSID);

  uint32_t t0 = millis();

  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 25000) {
    delay(400);
    Serial.print('.');
  }

  Serial.println();

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("[NET] Falha ao conectar no Wi-Fi. Reiniciando..."));
    delay(5000);
    ESP.restart();
  }

  Serial.println(F("[NET] Wi-Fi conectado."));
  Serial.printf("[NET] IP do receptor: %s\n", WiFi.localIP().toString().c_str());
  Serial.printf("[NET] RSSI: %d dBm\n", WiFi.RSSI());
}

// =============================================================================
// LER CORPO DA REQUISIÇÃO HTTP
// =============================================================================
static String readHttpBody(WebServer& srv) {
  if (srv.hasArg("plain")) {
    return srv.arg("plain");
  }

  String body;
  WiFiClient& client = srv.client();

  size_t len = srv.contentLength();

  if (len > MAX_BODY_BYTES) {
    Serial.println(F("[HTTP] Corpo muito grande."));
    return body;
  }

  if (len > 0) {
    body.reserve(len);

    const uint32_t t0 = millis();

    while (
      body.length() < len &&
      client.connected() &&
      millis() - t0 < 8000u
    ) {
      while (client.available() && body.length() < len) {
        body += static_cast<char>(client.read());
      }

      delay(1);
    }

    return body;
  }

  body.reserve(512);

  const uint32_t t0 = millis();

  while (
    client.connected() &&
    body.length() < MAX_BODY_BYTES &&
    millis() - t0 < 4000u
  ) {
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

// =============================================================================
// VALIDAR E NORMALIZAR JSON RECEBIDO DO TRANSMISSOR
// =============================================================================
static bool validarJsonDoTransmissor(
  const String& body,
  String& jsonFinal,
  String& erro
) {
  if (body.length() == 0) {
    erro = "corpo_vazio";
    return false;
  }

  JsonDocument entrada;

  DeserializationError err = deserializeJson(entrada, body);

  if (err) {
    erro = "json_invalido";
    return false;
  }

  /*
   * Campos obrigatórios esperados do transmissor:
   * id_maquina
   * status_ligado
   * valor_db
   * id_modelo
   * data_hora
   */
  if (
    entrada["id_maquina"].isNull() ||
    entrada["status_ligado"].isNull() ||
    entrada["valor_db"].isNull() ||
    entrada["id_modelo"].isNull()
  ) {
    erro = "campos_obrigatorios_ausentes";
    return false;
  }

  int id_maquina = entrada["id_maquina"] | 0;
  int status_ligado = entrada["status_ligado"] | 0;
  int valor_db = entrada["valor_db"] | 0;
  int id_modelo = entrada["id_modelo"] | 0;

  String data_hora = entrada["data_hora"] | "";

  /*
   * Se por algum motivo o transmissor mandar sem data_hora,
   * o receptor coloca a data e hora atual.
   */
  if (data_hora.length() == 0) {
    data_hora = formatDateTimeMysql(0);
  }

  /*
   * Pequenas travas para evitar valores inválidos.
   */
  if (id_maquina <= 0) {
    erro = "id_maquina_invalido";
    return false;
  }

  if (id_modelo <= 0) {
    erro = "id_modelo_invalido";
    return false;
  }

  if (status_ligado != 0 && status_ligado != 1) {
    erro = "status_ligado_invalido";
    return false;
  }

  if (valor_db < 0) {
    valor_db = 0;
  }

  if (valor_db > 100) {
    valor_db = 100;
  }

  /*
   * Monta o JSON final exatamente no formato da tabela.
   */
  JsonDocument saida;

  saida["id_maquina"] = id_maquina;
  saida["status_ligado"] = status_ligado;
  saida["valor_db"] = valor_db;
  saida["id_modelo"] = id_modelo;
  saida["data_hora"] = data_hora;

  jsonFinal.clear();
  serializeJson(saida, jsonFinal);

  return true;
}

// =============================================================================
// ENVIAR JSON PARA O PHP
// =============================================================================
static bool enviarParaPhp(
  const String& jsonBody,
  int* out_http_code,
  String* out_resp
) {
  if (out_http_code) {
    *out_http_code = -1;
  }

  if (out_resp) {
    out_resp->clear();
  }

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("[PHP] Wi-Fi desconectado."));
    return false;
  }

  HTTPClient http;

  http.setTimeout(PHP_HTTP_TIMEOUT_MS);
  http.begin(PHP_INGEST_URL);

  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Api-Token", PHP_API_TOKEN);

  Serial.println(F("[PHP] Enviando para o PHP/MySQL:"));
  Serial.println(jsonBody);

  int code = http.POST(jsonBody);

  if (out_http_code) {
    *out_http_code = code;
  }

  String resp;

  if (code > 0) {
    resp = http.getString();
  }

  http.end();

  if (out_resp) {
    *out_resp = resp;
  }

  Serial.printf("[PHP] HTTP code: %d\n", code);
  Serial.print(F("[PHP] Resposta: "));
  Serial.println(resp);

  if (code != 200) {
    return false;
  }

  /*
   * Esperado do PHP:
   * {"ok":true}
   */
  JsonDocument ack;

  if (deserializeJson(ack, resp)) {
    Serial.println(F("[PHP] Resposta nao esta em JSON."));
    return false;
  }

  if (ack["ok"] != true) {
    Serial.println(F("[PHP] PHP respondeu, mas ok nao veio como true."));
    return false;
  }

  Serial.println(F("[PHP] Dados enviados com sucesso."));

  return true;
}

// =============================================================================
// ROTA DE TESTE DO RECEPTOR
// =============================================================================
static void handleHealth() {
  String json = "{";
  json += "\"ok\":true,";
  json += "\"role\":\"receiver\",";
  json += "\"ip\":\"";
  json += WiFi.localIP().toString();
  json += "\",";
  json += "\"endpoint\":\"/api/v1/event\"";
  json += "}";

  server.send(200, "application/json", json);
}

// =============================================================================
// ROTA QUE RECEBE O JSON DO TRANSMISSOR
// =============================================================================
static void handleEventPost() {
  const String body = readHttpBody(server);

  Serial.println();
  Serial.println(F("==================================================="));
  Serial.println(F("[RX] Requisicao recebida do transmissor"));
  Serial.println(F("[RX] Corpo recebido:"));
  Serial.println(body);

  String jsonFinal;
  String erro;

  if (!validarJsonDoTransmissor(body, jsonFinal, erro)) {
    Serial.print(F("[RX] Erro ao validar JSON: "));
    Serial.println(erro);

    String resposta = "{";
    resposta += "\"ok\":false,";
    resposta += "\"error\":\"";
    resposta += erro;
    resposta += "\"";
    resposta += "}";

    server.send(422, "application/json", resposta);
    return;
  }

  Serial.println(F("[RX] JSON validado e preparado para o PHP:"));
  Serial.println(jsonFinal);

  int php_code = -1;
  String php_resp;

  if (!enviarParaPhp(jsonFinal, &php_code, &php_resp)) {
    Serial.println(F("[RX] Falha ao encaminhar para o PHP."));

    String resposta = "{";
    resposta += "\"ok\":false,";
    resposta += "\"error\":\"php_forward_failed\",";
    resposta += "\"php_http\":";
    resposta += String(php_code);
    resposta += "}";

    server.send(503, "application/json", resposta);
    return;
  }

  String resposta = "{";
  resposta += "\"ok\":true,";
  resposta += "\"php_http\":";
  resposta += String(php_code);
  resposta += ",";
  resposta += "\"json_enviado\":";
  resposta += jsonFinal;
  resposta += "}";

  Serial.println(F("[RX] ACK enviado ao transmissor."));
  Serial.println(resposta);

  server.send(200, "application/json", resposta);
}

// =============================================================================
// SETUP
// =============================================================================
void setup() {
  Serial.begin(115200);
  delay(200);

  Serial.println();
  Serial.println(F("==================================================="));
  Serial.println(F("ESP32 RECEPTOR"));
  Serial.println(F("Recebe JSON simples do transmissor e envia ao PHP"));
  Serial.println(F("Campos: id_maquina, status_ligado, valor_db, id_modelo, data_hora"));
  Serial.println(F("==================================================="));

  connectWifi();
  syncTimeNtp();

  server.on("/api/v1/event", HTTP_POST, handleEventPost);
  server.on("/health", HTTP_GET, handleHealth);

  server.begin();

  Serial.println(F("[HTTP] Servidor iniciado."));
  Serial.printf(
    "[HTTP] Aguardando POST do transmissor em: http://%s/api/v1/event\n",
    WiFi.localIP().toString().c_str()
  );

  Serial.println(F("[HTTP] Rota de teste: /health"));
}

// =============================================================================
// LOOP
// =============================================================================
void loop() {
  server.handleClient();
  yield();
}