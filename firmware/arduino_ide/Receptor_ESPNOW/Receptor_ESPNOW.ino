/**
 * NoiseGuard V3 — ESP32 RECEPTOR / GATEWAY
 * ESP-NOW -> fila RAM -> Wi-Fi/HTTPS -> PHP/MySQL.
 *
 * O ACK ESP-NOW é enviado quando o evento foi validado e colocado na fila local.
 * O envio ao PHP ocorre em uma tarefa separada e pode repetir indefinidamente sem
 * bloquear a recepção de novos pacotes (até a fila RAM atingir o limite).
 *
 * Requisitos:
 * - ESP32 Arduino Core 3.x
 * - ArduinoJson 7.x
 * - copie secrets.example.h para secrets.h e ajuste Wi-Fi/PHP/token
 */

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <time.h>
#include <cstring>
#include <cmath>

#include "secrets.h"
#include "EspNowProtocol.h"

using namespace NoiseGuardProtocol;

static constexpr uint32_t RADIO_QUEUE_CAPACITY = 24;
static constexpr uint32_t FORWARD_QUEUE_CAPACITY = 32;
static constexpr uint32_t HTTP_TIMEOUT_MS = 15000;
static constexpr uint32_t HTTP_RETRY_INITIAL_MS = 1000;
static constexpr uint32_t HTTP_RETRY_MAX_MS = 30000;
static constexpr uint32_t NTP_WAIT_MS = 12000;
static constexpr char NTP_SERVER[] = "pool.ntp.org";
static constexpr long GMT_OFFSET_SEC = -3 * 3600;
static constexpr int DAYLIGHT_OFFSET_SEC = 0;

struct ForwardEnvelope {
  EventPacket event;
  int16_t radio_rssi_dbm;
};

struct RecentEventKey {
  uint32_t boot_id;
  uint32_t seq;
  uint32_t event_crc32;
};

struct IncomingFrame {
  uint8_t src_mac[6];
  int16_t rssi;
  uint16_t len;
  uint8_t payload[sizeof(EventPacket)];
};

static QueueHandle_t g_radio_queue = nullptr;
static QueueHandle_t g_forward_queue = nullptr;
static TaskHandle_t g_radio_task = nullptr;
static TaskHandle_t g_forward_task = nullptr;
static RecentEventKey g_recent[32]{};
static size_t g_recent_next = 0;
static uint32_t g_last_net_print_ms = 0;

static uint32_t currentUnix() {
  time_t now = time(nullptr);
  return now > 0 ? static_cast<uint32_t>(now) : 0;
}

static bool clockIsValid() {
  return currentUnix() > 1700000000;
}

static void printNetworkInfo(const char* reason) {
  Serial.println();
  Serial.println(F("================ RECEPTOR V3 ================"));
  Serial.printf("[NET] Motivo   : %s\n", reason);
  Serial.printf("[NET] SSID     : %s\n", WiFi.SSID().c_str());
  Serial.printf("[NET] IP       : %s\n", WiFi.localIP().toString().c_str());
  Serial.printf("[NET] Gateway  : %s\n", WiFi.gatewayIP().toString().c_str());
  Serial.printf("[NET] Canal    : %d\n", WiFi.channel());
  Serial.printf("[NET] RSSI     : %d dBm\n", WiFi.RSSI());
  Serial.printf("[TIME] NTP     : %s\n", clockIsValid() ? "OK" : "PENDENTE");
  Serial.printf("[QUEUE] PHP    : %u/%lu\n",
                g_forward_queue ? static_cast<unsigned>(uxQueueMessagesWaiting(g_forward_queue)) : 0,
                static_cast<unsigned long>(FORWARD_QUEUE_CAPACITY));
  Serial.println(F("=============================================="));
}

static bool connectWifi() {
  if (WiFi.status() == WL_CONNECTED) return true;

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  WiFi.disconnect(false, false);
  delay(100);

#if USE_STATIC_IP
  IPAddress ip(RX_IP_OCTET_1, RX_IP_OCTET_2, RX_IP_OCTET_3, RX_IP_OCTET_4);
  IPAddress gateway(GW_IP_OCTET_1, GW_IP_OCTET_2, GW_IP_OCTET_3, GW_IP_OCTET_4);
  IPAddress subnet(255, 255, 255, 0);
  IPAddress dns1(8, 8, 8, 8);
  IPAddress dns2(1, 1, 1, 1);
  if (!WiFi.config(ip, gateway, subnet, dns1, dns2)) {
    Serial.println(F("[NET] Aviso: falha ao configurar IP fixo."));
  }
#endif

  Serial.printf("[NET] Conectando em %s", WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 25000UL) {
    delay(300);
    Serial.print('.');
  }
  Serial.println();

  if (WiFi.status() != WL_CONNECTED) {
    Serial.printf("[NET] Falha Wi-Fi (status=%d).\n", WiFi.status());
    return false;
  }
  printNetworkInfo("Wi-Fi conectado");
  return true;
}

static void syncNtp() {
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER);
  const uint32_t start = millis();
  while (!clockIsValid() && millis() - start < NTP_WAIT_MS) {
    delay(250);
  }
  Serial.println(clockIsValid() ? F("[TIME] NTP sincronizado.") : F("[TIME] NTP ainda indisponivel."));
}

static bool eventSeenRecently(const EventPacket& packet) {
  for (const RecentEventKey& key : g_recent) {
    if (key.boot_id == packet.tx_boot_id && key.seq == packet.event_seq &&
        key.event_crc32 == packet.event_crc32) {
      return true;
    }
  }
  return false;
}

static void rememberEvent(const EventPacket& packet) {
  g_recent[g_recent_next] = {packet.tx_boot_id, packet.event_seq, packet.event_crc32};
  g_recent_next = (g_recent_next + 1) % (sizeof(g_recent) / sizeof(g_recent[0]));
}

static bool ensurePeer(const uint8_t* mac) {
  if (esp_now_is_peer_exist(mac)) return true;
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = 0;  // segue o canal atual do Wi-Fi STA
  peer.encrypt = false;
  return esp_now_add_peer(&peer) == ESP_OK;
}

static void sendAck(const uint8_t* mac, const EventPacket& event, AckStatus status, int16_t rssi) {
  if (!ensurePeer(mac)) return;
  AckPacket ack{};
  ack.magic = MAGIC;
  ack.version = VERSION;
  ack.type = static_cast<uint8_t>(PacketType::Ack);
  ack.status = static_cast<uint8_t>(status);
  ack.network_id = ESPNOW_NETWORK_ID;
  ack.tx_boot_id = event.tx_boot_id;
  ack.event_seq = event.event_seq;
  ack.rx_unix = currentUnix();
  ack.radio_rssi_dbm = rssi;
  ack.queue_depth = g_forward_queue ? static_cast<uint16_t>(uxQueueMessagesWaiting(g_forward_queue)) : 0;
  ack.packet_crc32 = packetCrc(ack);
  esp_now_send(mac, reinterpret_cast<const uint8_t*>(&ack), sizeof(ack));
}

static void sendTimeSync(const uint8_t* mac, uint32_t tx_boot_id) {
  if (!clockIsValid() || !ensurePeer(mac)) return;
  TimeSyncPacket packet{};
  packet.magic = MAGIC;
  packet.version = VERSION;
  packet.type = static_cast<uint8_t>(PacketType::TimeSync);
  packet.network_id = ESPNOW_NETWORK_ID;
  packet.tx_boot_id = tx_boot_id;
  packet.rx_unix = currentUnix();
  packet.packet_crc32 = packetCrc(packet);
  esp_now_send(mac, reinterpret_cast<const uint8_t*>(&packet), sizeof(packet));
}

static uint32_t canonicalEventCrc(const EventPacket& packet) {
  String canonical;
  canonical.reserve(240);
  canonical += packet.device_id;
  canonical += '|';
  canonical += String(packet.event_seq);
  canonical += '|';
  canonical += String(packet.unix_start);
  canonical += '|';
  canonical += String(packet.unix_end);
  canonical += '|';
  canonical += String(packet.duration_ms);
  canonical += '|';
  canonical += String(packet.rms_min);
  canonical += '|';
  canonical += String(packet.rms_max);
  canonical += '|';
  canonical += String(packet.rms_mean);
  canonical += '|';
  canonical += String(packet.sample_count);
  canonical += '|';
  canonical += packet.event_uuid;
  canonical += '|';
  canonical += String(packet.tx_boot_id);
  return crc32Bytes(reinterpret_cast<const uint8_t*>(canonical.c_str()), canonical.length());
}

static void onEspNowReceive(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
  // Callback de Wi-Fi: mantenha curto. Apenas copia o frame para uma fila;
  // validação, dedupe, ACK e Serial acontecem na tarefa radioTask.
  if (!info || !data || !g_radio_queue || len <= 0 || len > static_cast<int>(sizeof(EventPacket))) return;

  IncomingFrame frame{};
  memcpy(frame.src_mac, info->src_addr, 6);
  frame.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
  frame.len = static_cast<uint16_t>(len);
  memcpy(frame.payload, data, len);
  xQueueSend(g_radio_queue, &frame, 0);
}

static void radioTask(void*) {
  IncomingFrame frame{};
  while (true) {
    if (xQueueReceive(g_radio_queue, &frame, portMAX_DELAY) != pdTRUE) continue;
    if (frame.len < 6) continue;

    const uint8_t type = frame.payload[5];
    if (type == static_cast<uint8_t>(PacketType::TimeRequest) &&
        frame.len == sizeof(TimeRequestPacket)) {
      TimeRequestPacket request{};
      memcpy(&request, frame.payload, sizeof(request));
      if (!headerIsValid(request.magic, request.version, request.network_id, ESPNOW_NETWORK_ID)) continue;
      if (request.packet_crc32 != packetCrc(request)) continue;
      sendTimeSync(frame.src_mac, request.tx_boot_id);
      continue;
    }

    if (type != static_cast<uint8_t>(PacketType::Event) || frame.len != sizeof(EventPacket)) continue;

    EventPacket event{};
    memcpy(&event, frame.payload, sizeof(event));
    if (!headerIsValid(event.magic, event.version, event.network_id, ESPNOW_NETWORK_ID) ||
        event.payload_size != sizeof(EventPacket) || event.packet_crc32 != packetCrc(event)) {
      continue;
    }

    if (event.event_crc32 != canonicalEventCrc(event)) {
      sendAck(frame.src_mac, event, AckStatus::Invalid, frame.rssi);
      Serial.printf("[ESPNOW] Evento #%lu rejeitado por CRC logico.\n",
                    static_cast<unsigned long>(event.event_seq));
      continue;
    }

    if (eventSeenRecently(event)) {
      sendAck(frame.src_mac, event, AckStatus::Duplicate, frame.rssi);
      continue;
    }

    ForwardEnvelope envelope{};
    envelope.event = event;
    envelope.radio_rssi_dbm = frame.rssi;
    if (xQueueSend(g_forward_queue, &envelope, 0) == pdTRUE) {
      rememberEvent(event);
      sendAck(frame.src_mac, event, AckStatus::Queued, frame.rssi);
      Serial.printf("[ESPNOW] #%lu recebido de %s RSSI=%d dBm filaPHP=%u\n",
                    static_cast<unsigned long>(event.event_seq), event.device_id,
                    static_cast<int>(frame.rssi),
                    static_cast<unsigned>(uxQueueMessagesWaiting(g_forward_queue)));
    } else {
      sendAck(frame.src_mac, event, AckStatus::QueueFull, frame.rssi);
      Serial.printf("[ESPNOW] Fila PHP cheia; #%lu NAO confirmado.\n",
                    static_cast<unsigned long>(event.event_seq));
    }
  }
}

static bool initEspNow() {
  if (esp_now_init() != ESP_OK) return false;
  if (esp_now_register_recv_cb(onEspNowReceive) != ESP_OK) return false;
  Serial.printf("[ESPNOW] Pronto no canal Wi-Fi %d.\n", WiFi.channel());
  return true;
}

static String buildJson(const ForwardEnvelope& envelope) {
  const EventPacket& ev = envelope.event;
  JsonDocument doc;
  doc["schema_version"] = 3;
  doc["sensor"] = "INMP441";
  doc["transport"] = "ESP-NOW";
  doc["tx_boot_id"] = ev.tx_boot_id;
  doc["device_id"] = ev.device_id;
  doc["role"] = "transmitter";
  doc["event_uuid"] = ev.event_uuid;
  doc["event_seq"] = ev.event_seq;
  doc["unix_start"] = ev.unix_start;
  doc["unix_end"] = ev.unix_end;
  doc["duration_ms"] = ev.duration_ms;

  // Nomes adc_* mantidos para compatibilidade com PHP/banco; valores são RMS do INMP441.
  doc["adc_min"] = ev.rms_min;
  doc["adc_max"] = ev.rms_max;
  doc["adc_mean"] = ev.rms_mean;
  doc["sample_count"] = ev.sample_count;
  doc["digital_support_hit"] = false;
  doc["integrity_crc32"] = ev.event_crc32;
  if (!isnan(ev.est_db_mean)) doc["est_db_mean_calibrated"] = ev.est_db_mean;

  doc["radio_rssi_dbm"] = envelope.radio_rssi_dbm;
  doc["tx_rssi_dbm"] = envelope.radio_rssi_dbm;  // compatibilidade histórica
  doc["rx_rssi_dbm"] = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
  doc["rx_unix"] = currentUnix();

  String json;
  serializeJson(doc, json);
  return json;
}

static bool postToPhp(const String& json, int& http_code, String& response) {
  http_code = -1;
  response = "";
  if (!connectWifi()) return false;

  WiFiClientSecure client;
#if ALLOW_INSECURE_TLS
  client.setInsecure();
#else
  if (strlen(PHP_ROOT_CA) == 0) {
    Serial.println(F("[HTTPS] PHP_ROOT_CA vazio e TLS inseguro desabilitado."));
    return false;
  }
  client.setCACert(PHP_ROOT_CA);
#endif

  HTTPClient http;
  http.setTimeout(HTTP_TIMEOUT_MS);
  if (!http.begin(client, PHP_INGEST_URL)) return false;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Api-Token", PHP_API_TOKEN);

  http_code = http.POST(json);
  if (http_code > 0) response = http.getString();
  http.end();

  if (http_code < 200 || http_code >= 300) return false;
  JsonDocument ack;
  if (deserializeJson(ack, response)) return false;
  return ack["ok"] == true;
}

static void forwardTask(void*) {
  ForwardEnvelope envelope{};
  while (true) {
    if (xQueueReceive(g_forward_queue, &envelope, portMAX_DELAY) != pdTRUE) continue;

    const String json = buildJson(envelope);
    uint32_t backoff = HTTP_RETRY_INITIAL_MS;
    bool delivered = false;
    while (!delivered) {
      int code = -1;
      String response;
      if (postToPhp(json, code, response)) {
        delivered = true;
        Serial.printf("[PHP] Evento #%lu gravado/duplicata reconhecida. HTTP=%d\n",
                      static_cast<unsigned long>(envelope.event.event_seq), code);
      } else {
        Serial.printf("[PHP] Falha evento #%lu HTTP=%d. Nova tentativa em %lu ms.\n",
                      static_cast<unsigned long>(envelope.event.event_seq), code,
                      static_cast<unsigned long>(backoff));
        vTaskDelay(pdMS_TO_TICKS(backoff));
        backoff = (backoff >= HTTP_RETRY_MAX_MS / 2) ? HTTP_RETRY_MAX_MS : backoff * 2;
      }
    }
  }
}

static void processSerial() {
  if (!Serial.available()) return;
  String cmd = Serial.readStringUntil('\n');
  cmd.trim();
  cmd.toUpperCase();
  if (cmd == "INFO" || cmd == "IP" || cmd == "REDE") {
    printNetworkInfo("comando serial");
  }
}

void setup() {
  Serial.begin(115200);
  delay(250);
  Serial.println();
  Serial.println(F("=== NoiseGuard RX V3 | ESP-NOW -> HTTPS ==="));

  g_radio_queue = xQueueCreate(RADIO_QUEUE_CAPACITY, sizeof(IncomingFrame));
  g_forward_queue = xQueueCreate(FORWARD_QUEUE_CAPACITY, sizeof(ForwardEnvelope));
  if (!g_radio_queue || !g_forward_queue) {
    Serial.println(F("[SYS] ERRO: filas internas nao foram criadas."));
    while (true) delay(1000);
  }

  while (!connectWifi()) delay(3000);
  syncNtp();
  if (!initEspNow()) {
    Serial.println(F("[ESPNOW] ERRO ao inicializar."));
    while (true) delay(1000);
  }

  xTaskCreatePinnedToCore(radioTask, "espnow_rx", 6144, nullptr, 2, &g_radio_task, 0);
  xTaskCreatePinnedToCore(forwardTask, "php_forward", 10240, nullptr, 1, &g_forward_task, 1);
  printNetworkInfo("inicializacao concluida");
}

void loop() {
  processSerial();

  if (WiFi.status() != WL_CONNECTED) {
    connectWifi();
    if (!clockIsValid()) syncNtp();
  }

  const uint32_t now = millis();
  if (now - g_last_net_print_ms >= 15000UL) {
    g_last_net_print_ms = now;
    Serial.printf("[LIVE] IP=%s CH=%d WiFi=%d RSSI=%d Q=%u NTP=%d\n",
                  WiFi.localIP().toString().c_str(), WiFi.channel(), WiFi.status() == WL_CONNECTED,
                  WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0,
                  static_cast<unsigned>(uxQueueMessagesWaiting(g_forward_queue)), clockIsValid());
  }
  delay(20);
}
