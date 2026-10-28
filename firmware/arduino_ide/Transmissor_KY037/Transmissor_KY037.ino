/**
 * NoiseGuard V3 — ESP32 TRANSMISSOR
 * INMP441 (I2S) + LCD 16x2 + ESP-NOW.
 *
 * Arquitetura:
 *   INMP441 -> detecção de evento -> fila FreeRTOS -> ESP-NOW -> receptor
 *
 * O transmissor não depende de IP, senha Wi-Fi, Internet ou PHP.
 * O SSID em secrets.h é usado somente para descobrir o canal 2,4 GHz do RX.
 *
 * Requisitos:
 * - ESP32 Arduino Core 3.x
 * - ArduinoJson NÃO é necessário no TX V3
 * - LiquidCrystal_I2C
 * - copie secrets.example.h para secrets.h e ajuste DEVICE_ID / SSID
 */

#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Preferences.h>
#include <ESP_I2S.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_random.h>
#include <sys/time.h>
#include <cmath>
#include <cstring>

#include "secrets.h"
#include "EspNowProtocol.h"

using namespace NoiseGuardProtocol;

// -----------------------------------------------------------------------------
// INMP441 / I2S
// -----------------------------------------------------------------------------
static constexpr int I2S_WS_PIN = 25;
static constexpr int I2S_SCK_PIN = 26;
static constexpr int I2S_SD_PIN = 33;
static constexpr uint32_t I2S_SAMPLE_RATE = 16000;
static constexpr size_t I2S_SAMPLES_PER_WINDOW = 512;

// Ajustar em campo a partir do Serial LIVE.
static constexpr uint32_t THRESHOLD_RMS_START = 800;
static constexpr uint32_t THRESHOLD_RMS_END = 600;
static constexpr uint32_t SAMPLE_INTERVAL_MS = 40;
static constexpr uint32_t SILENCE_DURATION_MS = 600;
static constexpr uint16_t DEBOUNCE_START_SAMPLES = 4;
static constexpr uint32_t MIN_EVENT_DURATION_MS = 200;

// Calibração opcional: dB = A * log10(RMS) + B.
static constexpr bool DB_CALIBRATION_ENABLED = false;
static constexpr float DB_CAL_A = 20.0f;
static constexpr float DB_CAL_B = 0.0f;

// -----------------------------------------------------------------------------
// LCD
// -----------------------------------------------------------------------------
static constexpr uint8_t LCD_I2C_ADDR = 0x27;
static constexpr uint8_t LCD_COLS = 16;
static constexpr uint8_t LCD_ROWS = 2;
static constexpr int LCD_SDA_PIN = 21;
static constexpr int LCD_SCL_PIN = 22;
static constexpr uint32_t LCD_REFRESH_MS = 250;

// -----------------------------------------------------------------------------
// ESP-NOW
// -----------------------------------------------------------------------------
static constexpr uint32_t EVENT_QUEUE_CAPACITY = 32;
static constexpr uint32_t ACK_TIMEOUT_MS = 1200;
static constexpr uint32_t RETRY_BASE_MS = 350;
static constexpr uint32_t CHANNEL_RESCAN_AFTER_ATTEMPTS = 5;
static constexpr uint32_t TIME_REQUEST_UNSYNCED_MS = 10000;
static constexpr uint32_t TIME_REQUEST_SYNCED_MS = 6UL * 60UL * 60UL * 1000UL;

static const uint8_t BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

struct SoundEventRecord {
  char event_uuid[64];
  uint32_t event_seq;
  uint32_t unix_start;
  uint32_t unix_end;
  uint32_t duration_ms;
  uint32_t rms_min;
  uint32_t rms_max;
  uint32_t rms_mean;
  uint32_t sample_count;
  uint32_t start_uptime_ms;
  uint32_t end_uptime_ms;
  float est_db_mean;
  uint32_t event_crc32;
};

static I2SClass g_i2s;
static int32_t g_i2s_buffer[I2S_SAMPLES_PER_WINDOW];
static LiquidCrystal_I2C g_lcd(LCD_I2C_ADDR, LCD_COLS, LCD_ROWS);
static QueueHandle_t g_event_queue = nullptr;
static TaskHandle_t g_network_task = nullptr;

static volatile uint32_t g_last_rms = 0;
static volatile bool g_event_active = false;
static volatile bool g_link_ok = false;
static volatile uint8_t g_radio_channel = 0;
static volatile int16_t g_last_radio_rssi = 0;
static volatile uint32_t g_last_ack_ms = 0;

static portMUX_TYPE g_rx_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool g_ack_pending = false;
static AckPacket g_last_ack{};
static volatile bool g_time_sync_pending = false;
static uint32_t g_pending_unix = 0;

static bool clockIsValid() {
  time_t now = time(nullptr);
  return now > 1700000000;
}

static uint32_t currentUnix() {
  time_t now = time(nullptr);
  return now > 0 ? static_cast<uint32_t>(now) : 0;
}

static void applyUnixTime(uint32_t unix_time) {
  if (unix_time < 1700000000) return;
  timeval tv{};
  tv.tv_sec = unix_time;
  tv.tv_usec = 0;
  settimeofday(&tv, nullptr);
}

static uint32_t nextPersistentEventSeq() {
  static Preferences prefs;
  static bool opened = false;
  if (!opened) {
    prefs.begin("ng_tx_evt", false);
    opened = true;
  }
  uint32_t value = prefs.getUInt("seq", 0) + 1;
  prefs.putUInt("seq", value);
  return value;
}

static uint32_t canonicalEventCrc(const SoundEventRecord& ev, uint32_t boot_id) {
  String canonical;
  canonical.reserve(240);
  canonical += DEVICE_ID;
  canonical += '|';
  canonical += String(ev.event_seq);
  canonical += '|';
  canonical += String(ev.unix_start);
  canonical += '|';
  canonical += String(ev.unix_end);
  canonical += '|';
  canonical += String(ev.duration_ms);
  canonical += '|';
  canonical += String(ev.rms_min);
  canonical += '|';
  canonical += String(ev.rms_max);
  canonical += '|';
  canonical += String(ev.rms_mean);
  canonical += '|';
  canonical += String(ev.sample_count);
  canonical += '|';
  canonical += ev.event_uuid;
  canonical += '|';
  canonical += String(boot_id);
  return crc32Bytes(reinterpret_cast<const uint8_t*>(canonical.c_str()), canonical.length());
}

static uint32_t readRmsLevel() {
  const size_t bytes = g_i2s.readBytes(reinterpret_cast<char*>(g_i2s_buffer), sizeof(g_i2s_buffer));
  const size_t n = bytes / sizeof(int32_t);
  if (n == 0) return 0;

  // Remove o componente DC antes do RMS. O INMP441 entrega dados úteis de ~24 bits
  // dentro do slot de 32 bits, por isso o deslocamento de 8 bits.
  double mean = 0.0;
  for (size_t i = 0; i < n; ++i) {
    mean += static_cast<double>(g_i2s_buffer[i] >> 8);
  }
  mean /= static_cast<double>(n);

  double sum_sq = 0.0;
  for (size_t i = 0; i < n; ++i) {
    const double centered = static_cast<double>(g_i2s_buffer[i] >> 8) - mean;
    sum_sq += centered * centered;
  }
  return static_cast<uint32_t>(sqrt(sum_sq / static_cast<double>(n)));
}

static float rmsToDb(uint32_t rms) {
  if (!DB_CALIBRATION_ENABLED || rms == 0) return NAN;
  return DB_CAL_A * log10f(static_cast<float>(rms)) + DB_CAL_B;
}

class EventDetector {
 public:
  bool begin() {
    g_i2s.setPins(I2S_SCK_PIN, I2S_WS_PIN, -1, I2S_SD_PIN);
    const bool ok = g_i2s.begin(I2S_MODE_STD, I2S_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_32BIT,
                                I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT);
    Serial.println(ok ? F("[I2S] INMP441 OK.") : F("[I2S] FALHA ao iniciar INMP441."));
    return ok;
  }

  bool poll(SoundEventRecord& ready, uint32_t boot_id) {
    const uint32_t now_ms = millis();
    if (now_ms - last_sample_ms_ < SAMPLE_INTERVAL_MS) return false;
    last_sample_ms_ = now_ms;

    const uint32_t level = readRmsLevel();
    g_last_rms = level;
    const uint32_t now_unix = currentUnix();

    if (!active_) {
      if (level >= THRESHOLD_RMS_START) {
        if (debounce_count_ == 0) {
          candidate_start_ms_ = now_ms;
          candidate_start_unix_ = now_unix;
          candidate_min_ = level;
          candidate_max_ = level;
          candidate_sum_ = level;
          candidate_samples_ = 1;
        } else {
          if (level < candidate_min_) candidate_min_ = level;
          if (level > candidate_max_) candidate_max_ = level;
          candidate_sum_ += level;
          candidate_samples_++;
        }
        debounce_count_++;

        if (debounce_count_ >= DEBOUNCE_START_SAMPLES) {
          active_ = true;
          g_event_active = true;
          start_ms_ = candidate_start_ms_;
          start_unix_ = candidate_start_unix_;
          last_signal_ms_ = now_ms;
          last_signal_unix_ = now_unix;
          rms_min_ = candidate_min_;
          rms_max_ = candidate_max_;
          rms_sum_ = candidate_sum_;
          sample_count_ = candidate_samples_;
          silence_start_ms_ = 0;
          debounce_count_ = 0;
          Serial.println(F("[EVT] Inicio confirmado."));
        }
      } else {
        debounce_count_ = 0;
        candidate_samples_ = 0;
      }
      return false;
    }

    if (level >= THRESHOLD_RMS_END) {
      if (level < rms_min_) rms_min_ = level;
      if (level > rms_max_) rms_max_ = level;
      rms_sum_ += level;
      sample_count_++;
      last_signal_ms_ = now_ms;
      last_signal_unix_ = now_unix;
      silence_start_ms_ = 0;
    } else if (silence_start_ms_ == 0) {
      silence_start_ms_ = now_ms;
    }

    if (silence_start_ms_ != 0 && now_ms - silence_start_ms_ >= SILENCE_DURATION_MS) {
      active_ = false;
      g_event_active = false;

      const uint32_t duration_ms = last_signal_ms_ - start_ms_;
      if (duration_ms < MIN_EVENT_DURATION_MS || sample_count_ == 0) {
        Serial.printf("[EVT] Descartado: %lu ms / %lu amostras.\n",
                      static_cast<unsigned long>(duration_ms),
                      static_cast<unsigned long>(sample_count_));
        reset_();
        return false;
      }

      memset(&ready, 0, sizeof(ready));
      ready.event_seq = nextPersistentEventSeq();
      ready.unix_start = start_unix_;
      ready.unix_end = last_signal_unix_;
      ready.duration_ms = duration_ms;
      ready.rms_min = rms_min_;
      ready.rms_max = rms_max_;
      ready.rms_mean = static_cast<uint32_t>(rms_sum_ / sample_count_);
      ready.sample_count = sample_count_;
      ready.start_uptime_ms = start_ms_;
      ready.end_uptime_ms = last_signal_ms_;
      ready.est_db_mean = rmsToDb(ready.rms_mean);

      const uint64_t mac = ESP.getEfuseMac();
      const uint32_t rnd = esp_random();
      snprintf(ready.event_uuid, sizeof(ready.event_uuid), "%s-%08llX-%lu-%08lX",
               DEVICE_ID,
               static_cast<unsigned long long>(mac),
               static_cast<unsigned long>(ready.event_seq),
               static_cast<unsigned long>(rnd));
      ready.event_crc32 = canonicalEventCrc(ready, boot_id);

      Serial.printf("[EVT] Fim #%lu dur=%lu ms RMS min/max/med=%lu/%lu/%lu\n",
                    static_cast<unsigned long>(ready.event_seq),
                    static_cast<unsigned long>(ready.duration_ms),
                    static_cast<unsigned long>(ready.rms_min),
                    static_cast<unsigned long>(ready.rms_max),
                    static_cast<unsigned long>(ready.rms_mean));
      reset_();
      return true;
    }
    return false;
  }

 private:
  bool active_ = false;
  uint32_t last_sample_ms_ = 0;
  uint16_t debounce_count_ = 0;
  uint32_t candidate_start_ms_ = 0;
  uint32_t candidate_start_unix_ = 0;
  uint32_t candidate_min_ = UINT32_MAX;
  uint32_t candidate_max_ = 0;
  uint64_t candidate_sum_ = 0;
  uint32_t candidate_samples_ = 0;

  uint32_t start_ms_ = 0;
  uint32_t start_unix_ = 0;
  uint32_t last_signal_ms_ = 0;
  uint32_t last_signal_unix_ = 0;
  uint32_t silence_start_ms_ = 0;
  uint32_t rms_min_ = UINT32_MAX;
  uint32_t rms_max_ = 0;
  uint64_t rms_sum_ = 0;
  uint32_t sample_count_ = 0;

  void reset_() {
    debounce_count_ = 0;
    candidate_samples_ = 0;
    candidate_min_ = UINT32_MAX;
    candidate_max_ = 0;
    candidate_sum_ = 0;
    silence_start_ms_ = 0;
    rms_min_ = UINT32_MAX;
    rms_max_ = 0;
    rms_sum_ = 0;
    sample_count_ = 0;
  }
};

static EventDetector g_detector;
static uint32_t g_boot_id = 0;

static int discoverWifiChannel() {
  Serial.printf("[RADIO] Procurando SSID '%s' para descobrir o canal...\n", CHANNEL_DISCOVERY_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, false);
  const int count = WiFi.scanNetworks(false, true);
  int found_channel = 0;
  for (int i = 0; i < count; ++i) {
    if (WiFi.SSID(i) == CHANNEL_DISCOVERY_SSID) {
      found_channel = WiFi.channel(i);
      break;
    }
  }
  WiFi.scanDelete();
  if (found_channel > 0) {
    Serial.printf("[RADIO] Canal encontrado: %d\n", found_channel);
  } else {
    Serial.println(F("[RADIO] SSID nao encontrado; nova tentativa sera feita."));
  }
  return found_channel;
}

static bool configureEspNowOnChannel(uint8_t channel) {
  if (channel == 0) return false;
  esp_now_deinit();
  esp_wifi_set_promiscuous(true);
  const esp_err_t ch = esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);
  if (ch != ESP_OK) return false;
  if (esp_now_init() != ESP_OK) return false;

  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, BROADCAST_MAC, 6);
  peer.channel = 0;
  peer.encrypt = false;
  if (!esp_now_is_peer_exist(BROADCAST_MAC) && esp_now_add_peer(&peer) != ESP_OK) return false;
  return true;
}

static void onEspNowReceive(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
  if (!info || !data || len < 6) return;
  const uint8_t type = data[5];  // magic(4), version(1), type(1)

  if (type == static_cast<uint8_t>(PacketType::Ack) && len == static_cast<int>(sizeof(AckPacket))) {
    AckPacket ack{};
    memcpy(&ack, data, sizeof(ack));
    if (!headerIsValid(ack.magic, ack.version, ack.network_id, ESPNOW_NETWORK_ID)) return;
    if (ack.packet_crc32 != packetCrc(ack)) return;

    portENTER_CRITICAL(&g_rx_mux);
    g_last_ack = ack;
    g_ack_pending = true;
    g_last_radio_rssi = ack.radio_rssi_dbm;
    g_pending_unix = ack.rx_unix;
    g_time_sync_pending = ack.rx_unix >= 1700000000;
    portEXIT_CRITICAL(&g_rx_mux);
    if (g_network_task) xTaskNotifyGive(g_network_task);
    return;
  }

  if (type == static_cast<uint8_t>(PacketType::TimeSync) && len == static_cast<int>(sizeof(TimeSyncPacket))) {
    TimeSyncPacket packet{};
    memcpy(&packet, data, sizeof(packet));
    if (!headerIsValid(packet.magic, packet.version, packet.network_id, ESPNOW_NETWORK_ID)) return;
    if (packet.tx_boot_id != g_boot_id || packet.packet_crc32 != packetCrc(packet)) return;

    portENTER_CRITICAL(&g_rx_mux);
    g_pending_unix = packet.rx_unix;
    g_time_sync_pending = packet.rx_unix >= 1700000000;
    portEXIT_CRITICAL(&g_rx_mux);
    if (g_network_task) xTaskNotifyGive(g_network_task);
  }
}

static void consumePendingTimeSync() {
  uint32_t unix_time = 0;
  bool pending = false;
  portENTER_CRITICAL(&g_rx_mux);
  if (g_time_sync_pending) {
    unix_time = g_pending_unix;
    g_time_sync_pending = false;
    pending = true;
  }
  portEXIT_CRITICAL(&g_rx_mux);
  if (pending) {
    applyUnixTime(unix_time);
    Serial.printf("[TIME] Sincronizado pelo receptor: %lu\n", static_cast<unsigned long>(unix_time));
  }
}

static void requestTime() {
  TimeRequestPacket packet{};
  packet.magic = MAGIC;
  packet.version = VERSION;
  packet.type = static_cast<uint8_t>(PacketType::TimeRequest);
  packet.network_id = ESPNOW_NETWORK_ID;
  packet.tx_boot_id = g_boot_id;
  packet.packet_crc32 = packetCrc(packet);
  esp_now_send(BROADCAST_MAC, reinterpret_cast<const uint8_t*>(&packet), sizeof(packet));
}

static void repairTimestampsIfNeeded(SoundEventRecord& ev) {
  if (ev.unix_start >= 1700000000 && ev.unix_end >= 1700000000) return;
  if (!clockIsValid()) return;

  const uint32_t now_unix = currentUnix();
  const uint32_t now_ms = millis();
  const uint32_t age_end_sec = (now_ms - ev.end_uptime_ms) / 1000UL;
  const uint32_t reconstructed_end = now_unix > age_end_sec ? now_unix - age_end_sec : now_unix;
  const uint32_t duration_sec = ev.duration_ms / 1000UL;
  ev.unix_end = reconstructed_end;
  ev.unix_start = reconstructed_end > duration_sec ? reconstructed_end - duration_sec : reconstructed_end;
  ev.event_crc32 = canonicalEventCrc(ev, g_boot_id);
}

static EventPacket buildEventPacket(SoundEventRecord ev) {
  repairTimestampsIfNeeded(ev);
  EventPacket packet{};
  packet.magic = MAGIC;
  packet.version = VERSION;
  packet.type = static_cast<uint8_t>(PacketType::Event);
  packet.payload_size = sizeof(EventPacket);
  packet.network_id = ESPNOW_NETWORK_ID;
  packet.tx_boot_id = g_boot_id;
  packet.event_seq = ev.event_seq;
  packet.unix_start = ev.unix_start;
  packet.unix_end = ev.unix_end;
  packet.duration_ms = ev.duration_ms;
  packet.rms_min = ev.rms_min;
  packet.rms_max = ev.rms_max;
  packet.rms_mean = ev.rms_mean;
  packet.sample_count = ev.sample_count;
  packet.event_crc32 = ev.event_crc32;
  packet.est_db_mean = ev.est_db_mean;
  strlcpy(packet.device_id, DEVICE_ID, sizeof(packet.device_id));
  strlcpy(packet.event_uuid, ev.event_uuid, sizeof(packet.event_uuid));
  packet.packet_crc32 = packetCrc(packet);
  return packet;
}

static bool takeMatchingAck(uint32_t seq, AckPacket& out) {
  bool matched = false;
  portENTER_CRITICAL(&g_rx_mux);
  if (g_ack_pending && g_last_ack.tx_boot_id == g_boot_id && g_last_ack.event_seq == seq) {
    out = g_last_ack;
    g_ack_pending = false;
    matched = true;
  }
  portEXIT_CRITICAL(&g_rx_mux);
  return matched;
}

static void networkTask(void*) {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  int channel = 0;
  uint32_t attempts_without_ack = 0;
  uint32_t last_time_request_ms = 0;

  while (true) {
    if (channel == 0) {
      channel = discoverWifiChannel();
      if (channel <= 0 || !configureEspNowOnChannel(static_cast<uint8_t>(channel))) {
        channel = 0;
        g_link_ok = false;
        vTaskDelay(pdMS_TO_TICKS(3000));
        continue;
      }
      esp_now_register_recv_cb(onEspNowReceive);
      g_radio_channel = static_cast<uint8_t>(channel);
      Serial.printf("[RADIO] ESP-NOW pronto no canal %d.\n", channel);
    }

    consumePendingTimeSync();
    const uint32_t now = millis();
    const uint32_t time_interval = clockIsValid() ? TIME_REQUEST_SYNCED_MS : TIME_REQUEST_UNSYNCED_MS;
    if (now - last_time_request_ms >= time_interval || last_time_request_ms == 0) {
      requestTime();
      last_time_request_ms = now;
    }

    SoundEventRecord ev{};
    if (xQueueReceive(g_event_queue, &ev, pdMS_TO_TICKS(100)) != pdTRUE) continue;

    // Antes do primeiro envio, dê uma chance curta ao RX para fornecer NTP.
    // Isso não bloqueia a captura: somente esta tarefa de rádio aguarda.
    if (!clockIsValid()) {
      requestTime();
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(700));
      consumePendingTimeSync();
    }

    bool delivered = false;
    while (!delivered) {
      consumePendingTimeSync();
      EventPacket packet = buildEventPacket(ev);
      const esp_err_t send_result = esp_now_send(BROADCAST_MAC,
          reinterpret_cast<const uint8_t*>(&packet), sizeof(packet));

      if (send_result == ESP_OK) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ACK_TIMEOUT_MS));
        consumePendingTimeSync();
        AckPacket ack{};
        if (takeMatchingAck(ev.event_seq, ack)) {
          const AckStatus status = static_cast<AckStatus>(ack.status);
          if (status == AckStatus::Queued || status == AckStatus::Duplicate) {
            delivered = true;
            attempts_without_ack = 0;
            g_link_ok = true;
            g_last_ack_ms = millis();
            Serial.printf("[RADIO] ACK #%lu status=%u filaRX=%u RSSI=%d dBm\n",
                          static_cast<unsigned long>(ev.event_seq),
                          static_cast<unsigned>(ack.status),
                          static_cast<unsigned>(ack.queue_depth),
                          static_cast<int>(ack.radio_rssi_dbm));
            break;
          }
        }
      }

      g_link_ok = false;
      attempts_without_ack++;
      Serial.printf("[RADIO] Sem ACK #%lu (tentativa %lu).\n",
                    static_cast<unsigned long>(ev.event_seq),
                    static_cast<unsigned long>(attempts_without_ack));

      if (attempts_without_ack >= CHANNEL_RESCAN_AFTER_ATTEMPTS) {
        attempts_without_ack = 0;
        channel = 0;
        break;  // volta ao laço principal, redescobre canal e reenvia o mesmo evento
      }
      vTaskDelay(pdMS_TO_TICKS(RETRY_BASE_MS));
    }

    if (!delivered) {
      // Recoloca na frente lógica da fila após mudança de canal. Como a Queue FreeRTOS
      // não oferece push-front simples, mantemos o evento local até o rádio voltar.
      while (!delivered) {
        if (channel == 0) {
          channel = discoverWifiChannel();
          if (channel <= 0 || !configureEspNowOnChannel(static_cast<uint8_t>(channel))) {
            channel = 0;
            vTaskDelay(pdMS_TO_TICKS(3000));
            continue;
          }
          esp_now_register_recv_cb(onEspNowReceive);
          g_radio_channel = static_cast<uint8_t>(channel);
        }
        EventPacket packet = buildEventPacket(ev);
        if (esp_now_send(BROADCAST_MAC, reinterpret_cast<const uint8_t*>(&packet), sizeof(packet)) == ESP_OK) {
          ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ACK_TIMEOUT_MS));
          consumePendingTimeSync();
          AckPacket ack{};
          if (takeMatchingAck(ev.event_seq, ack)) {
            const AckStatus status = static_cast<AckStatus>(ack.status);
            if (status == AckStatus::Queued || status == AckStatus::Duplicate) {
              delivered = true;
              g_link_ok = true;
              g_last_ack_ms = millis();
              break;
            }
          }
        }
        g_link_ok = false;
        vTaskDelay(pdMS_TO_TICKS(750));
      }
    }
  }
}

static void setupLcd() {
  Wire.begin(LCD_SDA_PIN, LCD_SCL_PIN);
  g_lcd.init();
  g_lcd.backlight();
  g_lcd.clear();
  g_lcd.setCursor(0, 0);
  g_lcd.print("NoiseGuard V3");
  g_lcd.setCursor(0, 1);
  g_lcd.print("ESP-NOW + I2S");
  delay(1000);
  g_lcd.clear();
}

static void updateUi() {
  static uint32_t last_ms = 0;
  const uint32_t now = millis();
  if (now - last_ms < LCD_REFRESH_MS) return;
  last_ms = now;

  const uint32_t rms = g_last_rms;
  const UBaseType_t queued = g_event_queue ? uxQueueMessagesWaiting(g_event_queue) : 0;

  char line1[17]{};
  char line2[17]{};
  snprintf(line1, sizeof(line1), "RMS:%-6lu Q:%u",
           static_cast<unsigned long>(rms), static_cast<unsigned>(queued));
  if (g_event_active) {
    snprintf(line2, sizeof(line2), "EVENTO CH:%u", static_cast<unsigned>(g_radio_channel));
  } else if (g_link_ok) {
    snprintf(line2, sizeof(line2), "RX OK %ddBm C%u", static_cast<int>(g_last_radio_rssi),
             static_cast<unsigned>(g_radio_channel));
  } else {
    snprintf(line2, sizeof(line2), "MONITOR CH:%u", static_cast<unsigned>(g_radio_channel));
  }

  g_lcd.setCursor(0, 0);
  g_lcd.print(line1);
  for (size_t i = strlen(line1); i < LCD_COLS; ++i) g_lcd.print(' ');
  g_lcd.setCursor(0, 1);
  g_lcd.print(line2);
  for (size_t i = strlen(line2); i < LCD_COLS; ++i) g_lcd.print(' ');

  if (DB_CALIBRATION_ENABLED) {
    Serial.printf("[LIVE] RMS=%lu dB=%.1f EVT=%d Q=%u CH=%u LINK=%d\n",
                  static_cast<unsigned long>(rms), rmsToDb(rms), g_event_active,
                  static_cast<unsigned>(queued), static_cast<unsigned>(g_radio_channel), g_link_ok);
  } else {
    Serial.printf("[LIVE] RMS=%lu dB=REL EVT=%d Q=%u CH=%u LINK=%d\n",
                  static_cast<unsigned long>(rms), g_event_active,
                  static_cast<unsigned>(queued), static_cast<unsigned>(g_radio_channel), g_link_ok);
  }
}

void setup() {
  Serial.begin(115200);
  delay(250);
  Serial.println();
  Serial.println(F("=== NoiseGuard TX V3 | INMP441 + ESP-NOW ==="));
  Serial.printf("DEVICE_ID=%s | canal via SSID=%s\n", DEVICE_ID, CHANNEL_DISCOVERY_SSID);

  g_boot_id = esp_random() ^ static_cast<uint32_t>(ESP.getEfuseMac()) ^ millis();
  Serial.printf("BOOT_ID=%08lX\n", static_cast<unsigned long>(g_boot_id));

  setupLcd();
  g_detector.begin();

  g_event_queue = xQueueCreate(EVENT_QUEUE_CAPACITY, sizeof(SoundEventRecord));
  if (!g_event_queue) {
    Serial.println(F("[SYS] ERRO: nao foi possivel criar fila de eventos."));
    while (true) delay(1000);
  }

  xTaskCreatePinnedToCore(networkTask, "espnow_tx", 8192, nullptr, 1, &g_network_task, 0);
}

void loop() {
  SoundEventRecord ready{};
  if (g_detector.poll(ready, g_boot_id)) {
    if (xQueueSend(g_event_queue, &ready, 0) != pdTRUE) {
      Serial.printf("[Q] FILA CHEIA: evento #%lu nao coube na RAM.\n",
                    static_cast<unsigned long>(ready.event_seq));
    } else {
      Serial.printf("[Q] Evento #%lu enfileirado. Pendentes=%u\n",
                    static_cast<unsigned long>(ready.event_seq),
                    static_cast<unsigned>(uxQueueMessagesWaiting(g_event_queue)));
    }
  }
  updateUi();
  delay(1);
}
