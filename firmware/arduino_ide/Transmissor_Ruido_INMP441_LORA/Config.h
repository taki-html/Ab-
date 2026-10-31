#pragma once
#include <Arduino.h>

#define NOISE_LCD_ENABLE 1

namespace Config {
// Identidade
static constexpr uint8_t NODE_ID = 1;
static constexpr uint8_t GATEWAY_NODE_ID = 100;
static constexpr uint8_t AREA_ID = 1;
static constexpr char DEVICE_ID[] = "RUIDO_FABRICA_01";
static constexpr char FIRMWARE_VERSION[] = "8.1.0";
static constexpr char SENSOR_NAME[] = "INMP441";
static constexpr char MONITORING_POINT[] = "Area fabril - ponto 01";

// INMP441 - I2S
static constexpr int I2S_WS_PIN = 25;
static constexpr int I2S_SCK_PIN = 26;
static constexpr int I2S_SD_PIN = 33;
static constexpr uint32_t SAMPLE_RATE = 32000;
static constexpr size_t FFT_SIZE = 2048; // 64 ms, 15.625 Hz/bin
static constexpr float FFT_RESOLUTION_HZ = float(SAMPLE_RATE) / float(FFT_SIZE);
static constexpr float ANALYSIS_MIN_HZ = 31.25f;
static constexpr float ANALYSIS_MAX_HZ = 15000.0f;

// LoRa SX1276 915 MHz
static constexpr long LORA_FREQUENCY_HZ = 915000000L;
static constexpr int LORA_SCK = 18;
static constexpr int LORA_MISO = 19;
static constexpr int LORA_MOSI = 23;
static constexpr int LORA_NSS = 13; // evita o pino de strap GPIO5
static constexpr int LORA_RST = 14;
static constexpr int LORA_DIO0 = 27;
static constexpr int LORA_TX_POWER_DBM = 14;
static constexpr int LORA_SF = 7;
static constexpr long LORA_BW = 125000L;
static constexpr int LORA_CR_DENOM = 5;
static constexpr uint8_t LORA_SYNC_WORD = 0x12; // rede LoRa privada ponto-a-ponto
static constexpr uint32_t ACK_TIMEOUT_MS = 900;
static constexpr uint8_t SEND_RETRIES = 3;

// LCD 16x2 (preserva o display do transmissor de ruido)
static constexpr uint8_t LCD_ADDR=0x27;
static constexpr int LCD_SDA=21;
static constexpr int LCD_SCL=22;
static constexpr uint32_t LCD_REFRESH_MS=500;

// Relatório
static constexpr uint32_t REPORT_INTERVAL_MS = 5000;
static constexpr uint32_t REPORT_JITTER_MS = 700;
static constexpr uint32_t SHIFT_CHECKPOINT_MS = 300000; // 5 min: reduz perda sem gravar flash a cada leitura
static constexpr float SLOW_TAU_SECONDS = 1.0f;
static constexpr uint8_t CAL_AVG_WINDOWS = 32; // ~2,0 s com FFT de 64 ms

// Referência provisória do datasheet do INMP441:
// 94 dB SPL @ 1 kHz -> pico digital típico -26 dBFS.
// Para RMS normalizado ao full-scale code: 94 - (-29.0103) = 123.0103 dB.
// Use somente até fazer calibração contra instrumento de referência.
static constexpr float DATASHEET_DB_RMS_OFFSET = 123.0103f;

// NR-15 / proteção auditiva
static constexpr float NR15_REFERENCE_DBA = 85.0f;
static constexpr float PROTECTED_TARGET_DBA = 85.0f;

// Preencha com o NRRsf do protetor REAL selecionado (CA válido).
// 0 = nenhum protetor cadastrado; o sistema apenas informa o NRRsf mínimo indicativo.
static constexpr float PROTECTOR_NRR_SF_DB = 0.0f;
static constexpr char PROTECTOR_NAME[] = "NAO_CONFIGURADO";
static_assert(LORA_NSS != I2S_WS_PIN && LORA_NSS != I2S_SCK_PIN && LORA_NSS != I2S_SD_PIN, "Conflito LoRa/I2S");
static_assert(LORA_SCK != LCD_SDA && LORA_SCK != LCD_SCL, "Conflito SPI/LCD");
}
