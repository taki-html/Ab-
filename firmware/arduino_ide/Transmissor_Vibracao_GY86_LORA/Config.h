
#pragma once
#include <Arduino.h>

namespace Config {

// ======================================================
// IDENTIFICACAO DO DISPOSITIVO
// ======================================================

static constexpr uint8_t NODE_ID = 2;
static constexpr uint8_t GATEWAY_NODE_ID = 100;
static constexpr uint8_t MACHINE_ID = 1;

static constexpr char DEVICE_ID[] = "VIBRACAO_MAQUINA_01";
static constexpr char FIRMWARE_VERSION[] = "8.2.0";
static constexpr char SENSOR_NAME[] = "GY-86/GY-87 (MPU6050 + barometro autodetect)";
static constexpr char MACHINE_NAME[] = "Maquina 1";
static constexpr char MONITORING_POINT[] = "Carcaca/mancal - ponto 01";

// ======================================================
// ESP32 DEVKIT V1 - 30 PINOS / I2C
// ======================================================

static constexpr int I2C_SDA = 21;
static constexpr int I2C_SCL = 22;

static constexpr uint32_t I2C_CLOCK = 400000;

static constexpr uint8_t MPU_ADDR = 0x68;
static constexpr uint8_t BARO_ADDR_1 = 0x77;
static constexpr uint8_t BARO_ADDR_2 = 0x76;
static constexpr uint8_t MAG_ADDR = 0x1E;

// ======================================================
// AQUISICAO E PROCESSAMENTO DE VIBRACAO
// ======================================================

// Frequencia de amostragem nominal: 1000 Hz
static constexpr uint32_t SAMPLE_RATE = 1000;

// FFT com 2048 amostras
static constexpr size_t FFT_SIZE = 2048;

// Resolucao espectral: aproximadamente 0.48828125 Hz
static constexpr float FFT_RESOLUTION_HZ =
    float(SAMPLE_RATE) / float(FFT_SIZE);

// Duracao nominal da janela: 2.048 segundos
static constexpr float FFT_WINDOW_SECONDS =
    float(FFT_SIZE) / float(SAMPLE_RATE);

// Frequencia de Nyquist: 500 Hz
static constexpr float NYQUIST_HZ =
    float(SAMPLE_RATE) / 2.0f;

// Faixa de analise espectral
static constexpr float ANALYSIS_MIN_HZ = 5.0f;
static constexpr float ANALYSIS_MAX_HZ = 180.0f;

// Limites inferiores para integracao espectral
// Evitam amplificacao excessiva de ruido em baixa frequencia
static constexpr float VELOCITY_MIN_HZ = 10.0f;
static constexpr float DISPLACEMENT_MIN_HZ = 10.0f;

// Identificacao dos picos espectrais
static constexpr float PEAK_MIN_SEPARATION_HZ = 8.0f;
static constexpr float PEAK_RELATIVE_MIN = 0.05f;

// ======================================================
// CONFIGURACAO DO MPU6050
// ======================================================

// AFS_SEL = 1: escala de +/-4 g
static constexpr uint8_t ACCEL_CONFIG_REG = 0x08;

// Escala maxima nominal do acelerometro
static constexpr float ACCEL_RANGE_G = 4.0f;

// Sensibilidade nominal para +/-4 g
static constexpr float ACCEL_LSB_PER_G = 8192.0f;

// Aceleracao convencional da gravidade
static constexpr float G_M_S2 = 9.80665f;

// Correcao global de escala
// Manter em 1.0 ate realizar calibracao experimental
static constexpr float ACCEL_SCALE_CORRECTION = 1.0f;

// DLPF_CFG = 1
// Largura de banda do acelerometro ~184 Hz
static constexpr uint8_t MPU_DLPF_CFG = 0x01;

// SMPLRT_DIV = 0
// Taxa interna nominal de 1000 Hz com DLPF habilitado
static constexpr uint8_t MPU_SAMPLE_RATE_DIV = 0x00;

// ======================================================
// CALIBRACAO INDIVIDUAL DOS EIXOS
// ======================================================

// Valores iniciais neutros.
// Preencher somente apos calibracao experimental.

// Offset de aceleracao em g
static constexpr float ACCEL_OFFSET_X_G = 0.0f;
static constexpr float ACCEL_OFFSET_Y_G = 0.0f;
static constexpr float ACCEL_OFFSET_Z_G = 0.0f;

// Fatores de correcao de escala por eixo
static constexpr float ACCEL_GAIN_X = 1.0f;
static constexpr float ACCEL_GAIN_Y = 1.0f;
static constexpr float ACCEL_GAIN_Z = 1.0f;

// ======================================================
// DIAGNOSTICO DA QUALIDADE DAS MEDICOES
// ======================================================

// Limite preliminar de proximidade da saturacao: 98%
// Sera utilizado na etapa de validacao da aquisicao.
static constexpr float ACCEL_SATURATION_RATIO = 0.98f;

// ======================================================
// REFERENCIA OFICIAL DO FABRICANTE DA MAQUINA
// ======================================================

// Preencher somente com documentacao oficial da maquina.

static constexpr bool MANUFACTURER_REFERENCE_AVAILABLE = false;

static constexpr float MANUFACTURER_NOMINAL_RPM = 0.0f;

static constexpr float MANUFACTURER_MAX_VELOCITY_MM_S = 0.0f;

static constexpr float MANUFACTURER_MAX_DISPLACEMENT_UM = 0.0f;

// ======================================================
// BASELINE DA MAQUINA SAUDAVEL
// ======================================================

static constexpr uint32_t BASELINE_MIN_WINDOWS = 20;

// Limites de classificacao por Z-score
static constexpr float Z_ATTENTION = 2.0f;
static constexpr float Z_ANOMALY = 3.0f;

// Valores minimos dos desvios utilizados na classificacao
static constexpr float VEL_STD_FLOOR = 0.20f;
static constexpr float DISP_STD_FLOOR = 2.0f;
static constexpr float HZ_STD_FLOOR = 2.0f;

// Limites de diferenca espectral
static constexpr float SPECTRAL_ATTENTION_PCT = 8.0f;
static constexpr float SPECTRAL_ANOMALY_PCT = 15.0f;

// ======================================================
// LORA SX1276 - 915 MHz
// PINAGEM VALIDADA NO HARDWARE
// ======================================================

static constexpr long LORA_FREQUENCY_HZ = 915000000L;

static constexpr int LORA_SCK = 18;
static constexpr int LORA_MISO = 19;
static constexpr int LORA_MOSI = 23;

// GPIO 5 validado no teste fisico
static constexpr int LORA_NSS = 5;

static constexpr int LORA_RST = 14;
static constexpr int LORA_DIO0 = 27;

// Parametros de comunicacao preservados
static constexpr int LORA_TX_POWER_DBM = 14;
static constexpr int LORA_SF = 7;
static constexpr long LORA_BW = 125000L;
static constexpr int LORA_CR_DENOM = 5;
static constexpr uint8_t LORA_SYNC_WORD = 0x12;

// Confirmacao de recebimento
static constexpr uint32_t ACK_TIMEOUT_MS = 900;
static constexpr uint8_t SEND_RETRIES = 3;

// Intervalo de transmissao
static constexpr uint32_t REPORT_INTERVAL_MS = 5000;
static constexpr uint32_t REPORT_JITTER_MS = 700;

// ======================================================
// VALIDACOES EM TEMPO DE COMPILACAO
// ======================================================

static_assert(
    FFT_SIZE >= 2 &&
    (FFT_SIZE & (FFT_SIZE - 1)) == 0,
    "FFT_SIZE deve ser uma potencia de 2"
);

static_assert(
    SAMPLE_RATE > 0,
    "SAMPLE_RATE deve ser maior que zero"
);

static_assert(
    ANALYSIS_MIN_HZ > 0 &&
    ANALYSIS_MIN_HZ < ANALYSIS_MAX_HZ,
    "Faixa de analise invalida"
);

static_assert(
    ANALYSIS_MAX_HZ < NYQUIST_HZ,
    "Frequencia de analise acima do limite de Nyquist"
);

static_assert(
    VELOCITY_MIN_HZ >= ANALYSIS_MIN_HZ &&
    VELOCITY_MIN_HZ < ANALYSIS_MAX_HZ,
    "Limite de integracao da velocidade invalido"
);

static_assert(
    DISPLACEMENT_MIN_HZ >= ANALYSIS_MIN_HZ &&
    DISPLACEMENT_MIN_HZ < ANALYSIS_MAX_HZ,
    "Limite de integracao do deslocamento invalido"
);

static_assert(
    ACCEL_CONFIG_REG == 0x08 &&
    ACCEL_LSB_PER_G == 8192.0f &&
    ACCEL_RANGE_G == 4.0f,
    "Configuracao de escala do MPU6050 inconsistente"
);

static_assert(
    I2C_SDA != I2C_SCL,
    "SDA e SCL nao podem ser iguais"
);

static_assert(
    LORA_SCK != I2C_SDA &&
    LORA_SCK != I2C_SCL,
    "Conflito SPI/I2C"
);

static_assert(
    LORA_MISO != I2C_SDA &&
    LORA_MISO != I2C_SCL,
    "Conflito SPI/I2C"
);

static_assert(
    LORA_MOSI != I2C_SDA &&
    LORA_MOSI != I2C_SCL,
    "Conflito SPI/I2C"
);

static_assert(
    LORA_NSS != I2C_SDA &&
    LORA_NSS != I2C_SCL,
    "Conflito NSS/I2C"
);

static_assert(
    LORA_RST != I2C_SDA &&
    LORA_RST != I2C_SCL,
    "Conflito RST/I2C"
);

static_assert(
    LORA_DIO0 != I2C_SDA &&
    LORA_DIO0 != I2C_SCL,
    "Conflito DIO0/I2C"
);

}
