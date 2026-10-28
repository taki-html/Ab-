// LEGADO V2: INMP441 + HTTP. Para novos testes use Transmissor_INMP441_ESPNOW.
/**
 * ESP32 TRANSMISSOR — 1× INMP441 (I2S MEMS), evento sonoro, JSON via HTTP, LCD.
 * Arquivo único para Arduino IDE.
 *
 * Bibliotecas:
 * - ArduinoJson 7.x
 * - LiquidCrystal_I2C (LCD I2C 16x2)
 *
 * Core ESP32: 3.x (usa ESP_I2S.h). Placa: ESP32 Dev Module / WROOM-32.
 */

// =============================================================================
// CONFIGURE AQUI — Wi-Fi e destino
// =============================================================================
#define WIFI_SSID "CHANGE_ME_SSID"
#define WIFI_PASS "CHANGE_ME_PASS"
#define RECEIVER_HOST "192.168.1.50"
#define RECEIVER_PORT 80
#define DEVICE_ID "TX_MAQUINA_01"

// =============================================================================
// INMP441 (I2S) — 1 microfone — ligações ESP32-WROOM-32
// =============================================================================
/*
 * INMP441          ESP32-WROOM-32
 * --------------------------------
 * VDD           -> 3V3
 * GND           -> GND
 * L/R           -> GND  (canal esquerdo; VDD = direito)
 * WS  (LRCL)    -> GPIO 25  (I2S_WS_PIN)
 * SCK (BCLK)    -> GPIO 26  (I2S_SCK_PIN)
 * SD  (DOUT)    -> GPIO 33  (I2S_SD_PIN)
 *
 * Captura: I2S 16 kHz, 32-bit (dados úteis ~24-bit).
 * Nível: RMS da janela a cada SAMPLE_INTERVAL_MS (não é ADC do KY-037).
 * JSON ainda usa campos adc_* = nível RMS escalado (compatível com PHP/banco).
 *
 * Fluxo: TX -> HTTP JSON -> ESP receptor -> PHP/MySQL
 */
#define I2S_WS_PIN 25
#define I2S_SCK_PIN 26
#define I2S_SD_PIN 33
#define I2S_SAMPLE_RATE 16000
#define I2S_SAMPLES_PER_WINDOW 512

/** Limiares de nível RMS (ajuste no campo; tipicamente milhares). */
#define THRESHOLD_RMS_START 800
#define THRESHOLD_RMS_END 600
#define SAMPLE_INTERVAL_MS 40
#define SILENCE_DURATION_MS 600
#define DEBOUNCE_START_SAMPLES 4
#define MIN_EVENT_DURATION_MS 200
#define HTTP_POST_TIMEOUT_MS 12000
#define HTTP_SEND_RETRIES 5
#define HTTP_RETRY_BACKOFF_MS 800
#define NTP_SERVER "pool.ntp.org"
#define GMT_OFFSET_SEC (-3 * 3600)
#define DAYLIGHT_OFFSET_SEC 0

/**
 * Estimativa de dB (opcional). Sem calibração (0/0) o LCD/Serial mostram REL.
 * dB_est = nivel_rms * DB_LINEAR_SLOPE + DB_LINEAR_OFFSET
 */
#define DB_LINEAR_SLOPE 0.0f
#define DB_LINEAR_OFFSET 0.0f

// =============================================================================
// LCD I2C 16x2
// =============================================================================
#define LCD_ENABLE 1
#define LCD_I2C_ADDR 0x27
#define LCD_COLS 16
#define LCD_ROWS 2
#define LCD_REFRESH_MS 250
#define LCD_SDA_PIN 21
#define LCD_SCL_PIN 22

// =============================================================================
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Preferences.h>
#include <esp_random.h>
#include <ESP_I2S.h>
#include <cstring>
#include <cmath>
#include <time.h>

struct SoundEventRecord {
  char event_uuid[96];
  uint32_t event_seq;
  time_t unix_start;
  time_t unix_end;
  uint32_t duration_ms;
  /** Nível RMS (campos nomeados adc_* por compatibilidade com o backend). */
  uint32_t adc_min;
  uint32_t adc_max;
  uint64_t adc_sum;
  uint32_t sample_count;
  bool digital_hit;
};

static I2SClass i2s;
static int32_t i2s_buf[I2S_SAMPLES_PER_WINDOW];

static uint32_t crc32_compute_string(const String& s) {
  uint32_t crc = 0xFFFFFFFFu;
  const uint8_t* data = reinterpret_cast<const uint8_t*>(s.c_str());
  for (size_t i = 0; i < s.length(); i++) {
    crc ^= data[i];
    for (int k = 0; k < 8; k++) {
      uint32_t mask = -(crc & 1u);
      crc = (crc >> 1) ^ (0xEDB88320u & mask);
    }
  }
  return ~crc;
}

static uint32_t nextPersistentEventSeq() {
  static Preferences prefs;
  static bool opened = false;
  if (!opened) {
    prefs.begin("tx_evt", false);
    opened = true;
  }
  uint32_t v = prefs.getUInt("seq", 0);
  v++;
  prefs.putUInt("seq", v);
  return v;
}

/**
 * Lê janela I2S e devolve RMS (nível relativo do som).
 * INMP441: amostra 32-bit com dados ~24-bit alinhados; desloca >> 8.
 */
static uint32_t readRmsLevel() {
  size_t bytes = i2s.readBytes(reinterpret_cast<char*>(i2s_buf), sizeof(i2s_buf));
  size_t n = bytes / sizeof(int32_t);
  if (n == 0) {
    return 0;
  }

  double sum_sq = 0.0;
  size_t used = 0;
  for (size_t i = 0; i < n; i++) {
    int32_t s = i2s_buf[i] >> 8;
    if (s == 0) {
      continue;
    }
    double v = static_cast<double>(s);
    sum_sq += v * v;
    used++;
  }
  if (used == 0) {
    return 0;
  }
  return static_cast<uint32_t>(sqrt(sum_sq / static_cast<double>(used)));
}

class EventDetector {
 public:
  void begin();
  bool poll(SoundEventRecord* out_ready);
  uint32_t lastLevel() const { return last_level_; }

 private:
  enum class Phase : uint8_t { Idle, Active };
  Phase phase_{Phase::Idle};
  uint32_t last_sample_ms_{0};
  uint16_t debounce_above_count_{0};
  uint16_t silence_below_count_{0};
  time_t active_start_unix_{0};
  uint32_t active_start_millis_{0};
  uint32_t level_min_{UINT32_MAX};
  uint32_t level_max_{0};
  uint64_t level_sum_{0};
  uint32_t sample_count_{0};
  uint32_t last_level_{0};

  void resetAccumulators_();
  void generateUuid_(char* out, size_t out_sz, uint32_t seq);
};

void EventDetector::begin() {
  phase_ = Phase::Idle;
  last_sample_ms_ = 0;
  debounce_above_count_ = 0;
  silence_below_count_ = 0;
  last_level_ = 0;

  i2s.setPins(I2S_SCK_PIN, I2S_WS_PIN, -1, I2S_SD_PIN);
  if (!i2s.begin(I2S_MODE_STD, I2S_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO,
                 I2S_STD_SLOT_LEFT)) {
    Serial.println(F("[I2S] FALHA ao iniciar INMP441 — verifique fiação."));
  } else {
    Serial.println(F("[I2S] INMP441 OK (16 kHz, mono L)."));
  }
}

void EventDetector::resetAccumulators_() {
  level_min_ = UINT32_MAX;
  level_max_ = 0;
  level_sum_ = 0;
  sample_count_ = 0;
}

void EventDetector::generateUuid_(char* out, size_t out_sz, uint32_t seq) {
  uint64_t mac = ESP.getEfuseMac();
  uint32_t rnd = esp_random();
  snprintf(out, out_sz, "%s-%08llX-%u-%08lX", DEVICE_ID, static_cast<unsigned long long>(mac),
           static_cast<unsigned>(seq), static_cast<unsigned long>(rnd));
}

bool EventDetector::poll(SoundEventRecord* out_ready) {
  const uint32_t now_ms = millis();
  if (now_ms - last_sample_ms_ < SAMPLE_INTERVAL_MS) {
    return false;
  }
  last_sample_ms_ = now_ms;

  const uint32_t level = readRmsLevel();
  last_level_ = level;
  const bool loud_start = level >= THRESHOLD_RMS_START;
  const bool quiet_end = level < THRESHOLD_RMS_END;

  switch (phase_) {
    case Phase::Idle:
      if (loud_start) {
        debounce_above_count_++;
        if (debounce_above_count_ >= DEBOUNCE_START_SAMPLES) {
          phase_ = Phase::Active;
          time(&active_start_unix_);
          active_start_millis_ = millis();
          resetAccumulators_();
          silence_below_count_ = 0;
          debounce_above_count_ = 0;
          Serial.println(F("[EVT] Início de evento (INMP441)."));
        }
      } else {
        debounce_above_count_ = 0;
      }
      break;

    case Phase::Active:
      if (level >= THRESHOLD_RMS_END) {
        if (level < level_min_) level_min_ = level;
        if (level > level_max_) level_max_ = level;
        level_sum_ += level;
        sample_count_++;
      }
      if (quiet_end) {
        silence_below_count_++;
      } else {
        silence_below_count_ = 0;
      }

      {
        const uint32_t silence_ms = silence_below_count_ * SAMPLE_INTERVAL_MS;
        if (silence_ms >= SILENCE_DURATION_MS) {
          const uint32_t dur_ms = millis() - active_start_millis_;
          phase_ = Phase::Idle;
          debounce_above_count_ = 0;
          silence_below_count_ = 0;

          if (dur_ms < MIN_EVENT_DURATION_MS || sample_count_ == 0) {
            Serial.printf("[EVT] Descartado (curto: %u ms / amostras %u)\n", dur_ms,
                          static_cast<unsigned>(sample_count_));
            return false;
          }

          time_t unix_end = 0;
          time(&unix_end);
          const uint32_t s_seq = nextPersistentEventSeq();

          memset(out_ready, 0, sizeof(SoundEventRecord));
          generateUuid_(out_ready->event_uuid, sizeof(out_ready->event_uuid), s_seq);
          out_ready->event_seq = s_seq;
          out_ready->unix_start = active_start_unix_;
          out_ready->unix_end = unix_end;
          out_ready->duration_ms = dur_ms;
          out_ready->adc_min = level_min_;
          out_ready->adc_max = level_max_;
          out_ready->adc_sum = level_sum_;
          out_ready->sample_count = sample_count_;
          out_ready->digital_hit = false;

          Serial.printf("[EVT] Fim seq=%u dur=%u ms RMS min/max=%u/%u\n",
                        static_cast<unsigned>(s_seq), static_cast<unsigned>(dur_ms),
                        static_cast<unsigned>(level_min_), static_cast<unsigned>(level_max_));
          return true;
        }
      }
      break;
  }
  return false;
}

static uint32_t s_tx_boot_id = 0;
#if LCD_ENABLE
static LiquidCrystal_I2C lcd(LCD_I2C_ADDR, LCD_COLS, LCD_ROWS);
#endif

class NetworkSender {
 public:
  void begin() {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
  }
  void setBootSessionId(uint32_t id) { s_tx_boot_id = id; }

  bool sendEvent(const SoundEventRecord& ev, int* out_http_code, String* out_body) {
    if (out_http_code) *out_http_code = -1;
    if (out_body) out_body->clear();
    if (!wifiEnsureConnected_()) return false;

    const uint32_t mean =
        ev.sample_count ? static_cast<uint32_t>(ev.adc_sum / ev.sample_count) : 0;

    String canonical;
    canonical.reserve(256);
    canonical += DEVICE_ID;
    canonical += '|';
    canonical += String(ev.event_seq);
    canonical += '|';
    canonical += String(static_cast<long>(ev.unix_start));
    canonical += '|';
    canonical += String(static_cast<long>(ev.unix_end));
    canonical += '|';
    canonical += String(ev.duration_ms);
    canonical += '|';
    canonical += String(ev.adc_min);
    canonical += '|';
    canonical += String(ev.adc_max);
    canonical += '|';
    canonical += String(mean);
    canonical += '|';
    canonical += String(ev.sample_count);
    canonical += '|';
    canonical += ev.event_uuid;
    canonical += '|';
    canonical += String(s_tx_boot_id);

    const uint32_t icrc = crc32_compute_string(canonical);

    JsonDocument doc;
    doc["schema_version"] = 1;
    doc["sensor"] = "INMP441";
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
    doc["adc_mean"] = mean;
    doc["sample_count"] = ev.sample_count;
    doc["digital_support_hit"] = false;
    doc["integrity_crc32"] = icrc;
    doc["tx_rssi_dbm"] = WiFi.RSSI();
    if (DB_LINEAR_SLOPE != 0.0f || DB_LINEAR_OFFSET != 0.0f) {
      doc["est_db_mean_calibrated"] =
          static_cast<float>(mean) * DB_LINEAR_SLOPE + DB_LINEAR_OFFSET;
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
      if (code > 0) resp = http.getString();
      http.end();
      if (out_body) *out_body = resp;

      if (code == 200 && resp.length() > 0) {
        JsonDocument ack;
        if (!deserializeJson(ack, resp) && ack["ok"] == true) {
          Serial.println(F("[NET] ACK receptor OK."));
          ok_final = true;
          break;
        }
      } else {
        Serial.printf("[NET] Falha HTTP=%d tentativa %d/%d\n", code, attempt + 1, HTTP_SEND_RETRIES);
      }
      delay(backoff);
      uint32_t nb = backoff * 2u;
      backoff = (nb > 8000u) ? 8000u : nb;
      wifiEnsureConnected_();
    }
    return ok_final;
  }

 private:
  bool wifiEnsureConnected_() {
    if (WiFi.status() == WL_CONNECTED) return true;
    Serial.printf("[NET] Wi-Fi %s ...\n", WIFI_SSID);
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
};

#define kPendingCap 10
static SoundEventRecord g_pending[kPendingCap];
static size_t g_pending_count = 0;
static EventDetector g_detector;
static NetworkSender g_net;
static uint32_t g_last_ui_ms = 0;

static void lcdShowBootScreen() {
#if LCD_ENABLE
  Wire.begin(LCD_SDA_PIN, LCD_SCL_PIN);
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Maquina:");
  lcd.setCursor(0, 1);
  lcd.print(DEVICE_ID);
  delay(1400);
  lcd.clear();
#endif
}

static void updateLcdAndSerial() {
  const uint32_t now = millis();
  if (now - g_last_ui_ms < LCD_REFRESH_MS) return;
  g_last_ui_ms = now;

  const uint32_t level = g_detector.lastLevel();
  const float db_est = static_cast<float>(level) * DB_LINEAR_SLOPE + DB_LINEAR_OFFSET;

#if LCD_ENABLE
  lcd.setCursor(0, 0);
  lcd.print("Maq:");
  lcd.print(DEVICE_ID);
  int len = 4 + strlen(DEVICE_ID);
  while (len < LCD_COLS) {
    lcd.print(' ');
    len++;
  }
  lcd.setCursor(0, 1);
  char line[17];
  if (DB_LINEAR_SLOPE != 0.0f || DB_LINEAR_OFFSET != 0.0f) {
    snprintf(line, sizeof(line), "dB:%6.1f R:%4u", db_est, static_cast<unsigned>(level));
  } else {
    snprintf(line, sizeof(line), "RMS:%4u dB:REL", static_cast<unsigned>(level));
  }
  lcd.print(line);
#endif

  if (DB_LINEAR_SLOPE != 0.0f || DB_LINEAR_OFFSET != 0.0f) {
    Serial.printf("[LIVE] dB=%.1f RMS=%u\n", db_est, static_cast<unsigned>(level));
  } else {
    Serial.printf("[LIVE] RMS=%u dB=REL (calibre slope/offset)\n", static_cast<unsigned>(level));
  }
}

static void syncTimeNtp() {
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER);
  Serial.print(F("[NTP] Aguardando..."));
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

static bool enqueuePending(const SoundEventRecord& ev) {
  if (g_pending_count >= kPendingCap) {
    Serial.println(F("[Q] Fila cheia."));
    return false;
  }
  g_pending[g_pending_count++] = ev;
  return true;
}

static void dequeueHead() {
  if (g_pending_count == 0) return;
  for (size_t i = 1; i < g_pending_count; i++) g_pending[i - 1] = g_pending[i];
  g_pending_count--;
}

static void flushQueue() {
  while (g_pending_count > 0) {
    int http_code = -1;
    String body;
    if (g_net.sendEvent(g_pending[0], &http_code, &body)) {
      Serial.printf("[Q] Enviado seq=%u\n", static_cast<unsigned>(g_pending[0].event_seq));
      dequeueHead();
    } else {
      Serial.printf("[Q] Falha seq=%u HTTP=%d\n", static_cast<unsigned>(g_pending[0].event_seq),
                    http_code);
      break;
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println(F("=== TX INMP441 — 1 microfone I2S ==="));
  Serial.printf("DEVICE_ID=%s RX=%s:%u\n", DEVICE_ID, RECEIVER_HOST, RECEIVER_PORT);
  Serial.printf("[I2S] WS=%u SCK=%u SD=%u | L/R->GND\n", static_cast<unsigned>(I2S_WS_PIN),
                static_cast<unsigned>(I2S_SCK_PIN), static_cast<unsigned>(I2S_SD_PIN));
  Serial.printf("[LCD] SDA=%u SCL=%u\n", static_cast<unsigned>(LCD_SDA_PIN),
                static_cast<unsigned>(LCD_SCL_PIN));

  g_detector.begin();
  lcdShowBootScreen();
  g_net.begin();
  g_net.setBootSessionId(static_cast<uint32_t>(esp_random() ^ millis()));
  Serial.printf("[SYS] tx_boot_id=%08lX\n", static_cast<unsigned long>(s_tx_boot_id));
  syncTimeNtp();
}

void loop() {
  SoundEventRecord ready{};
  if (g_detector.poll(&ready)) {
    if (!enqueuePending(ready)) {
      int c = -1;
      String b;
      g_net.sendEvent(ready, &c, &b);
    }
  }
  flushQueue();
  updateLcdAndSerial();
}
