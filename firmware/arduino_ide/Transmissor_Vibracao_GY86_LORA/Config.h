#pragma once
#include <Arduino.h>

namespace Config {
static constexpr uint8_t NODE_ID = 2;
static constexpr uint8_t GATEWAY_NODE_ID = 100;
static constexpr uint8_t MACHINE_ID = 1;
static constexpr char DEVICE_ID[] = "VIBRACAO_MAQUINA_01";
static constexpr char FIRMWARE_VERSION[] = "8.1.0";
static constexpr char SENSOR_NAME[] = "GY-86 (MPU6050 + barometro autodetect)";
static constexpr char MACHINE_NAME[] = "Maquina 1";
static constexpr char MONITORING_POINT[] = "Carcaca/mancal - ponto 01";

// ESP32 DevKit V1 30 pinos
static constexpr int I2C_SDA = 21;
static constexpr int I2C_SCL = 22;
static constexpr uint32_t I2C_CLOCK = 400000;
static constexpr uint8_t MPU_ADDR = 0x68;
static constexpr uint8_t BARO_ADDR_1 = 0x77;
static constexpr uint8_t BARO_ADDR_2 = 0x76;
static constexpr uint8_t MAG_ADDR = 0x1E;

// Aquisicao de vibracao. O MPU6050 fica em +/-8 g e DLPF ~184 Hz.
static constexpr uint32_t SAMPLE_RATE = 1000;
static constexpr size_t FFT_SIZE = 1024;
static constexpr float FFT_RESOLUTION_HZ = float(SAMPLE_RATE) / float(FFT_SIZE);
static constexpr float ANALYSIS_MIN_HZ = 5.0f;
static constexpr float ANALYSIS_MAX_HZ = 180.0f;
static constexpr float VELOCITY_MIN_HZ = 10.0f;
static constexpr float DISPLACEMENT_MIN_HZ = 10.0f; // evita amplificar deriva em 1/f^2
static constexpr float PEAK_MIN_SEPARATION_HZ = 8.0f;
static constexpr float PEAK_RELATIVE_MIN = 0.05f; // picos secundarios >= 5% da potencia do principal
static constexpr float ACCEL_LSB_PER_G = 4096.0f;
static constexpr float G_M_S2 = 9.80665f;
static constexpr float ACCEL_SCALE_CORRECTION = 1.0f;

// Referencia do fabricante: preencher somente com documento oficial da maquina.
static constexpr bool MANUFACTURER_REFERENCE_AVAILABLE = false;
static constexpr float MANUFACTURER_NOMINAL_RPM = 0.0f;
static constexpr float MANUFACTURER_MAX_VELOCITY_MM_S = 0.0f;
static constexpr float MANUFACTURER_MAX_DISPLACEMENT_UM = 0.0f;

// Baseline da maquina saudavel
static constexpr uint32_t BASELINE_MIN_WINDOWS = 20;
static constexpr float Z_ATTENTION = 2.0f;
static constexpr float Z_ANOMALY = 3.0f;
static constexpr float VEL_STD_FLOOR = 0.20f;
static constexpr float DISP_STD_FLOOR = 2.0f;
static constexpr float HZ_STD_FLOOR = 2.0f;
static constexpr float SPECTRAL_ATTENTION_PCT = 8.0f;
static constexpr float SPECTRAL_ANOMALY_PCT = 15.0f;

// LoRa SX1276 915 MHz
static constexpr long LORA_FREQUENCY_HZ = 915000000L;
static constexpr int LORA_SCK = 18;
static constexpr int LORA_MISO = 19;
static constexpr int LORA_MOSI = 23;
static constexpr int LORA_NSS = 13;
static constexpr int LORA_RST = 14;
static constexpr int LORA_DIO0 = 27;
static constexpr int LORA_TX_POWER_DBM = 14;
static constexpr int LORA_SF = 7;
static constexpr long LORA_BW = 125000L;
static constexpr int LORA_CR_DENOM = 5;
static constexpr uint8_t LORA_SYNC_WORD = 0x12; // rede LoRa privada ponto-a-ponto
static constexpr uint32_t ACK_TIMEOUT_MS = 900;
static constexpr uint8_t SEND_RETRIES = 3;
static constexpr uint32_t REPORT_INTERVAL_MS = 5000;
static constexpr uint32_t REPORT_JITTER_MS = 700;

static_assert(I2C_SDA != I2C_SCL, "SDA e SCL nao podem ser iguais");
static_assert(LORA_SCK != I2C_SDA && LORA_SCK != I2C_SCL, "Conflito SPI/I2C");
static_assert(LORA_MISO != I2C_SDA && LORA_MISO != I2C_SCL, "Conflito SPI/I2C");
static_assert(LORA_MOSI != I2C_SDA && LORA_MOSI != I2C_SCL, "Conflito SPI/I2C");
static_assert(LORA_NSS != I2C_SDA && LORA_NSS != I2C_SCL, "Conflito NSS/I2C");
}
