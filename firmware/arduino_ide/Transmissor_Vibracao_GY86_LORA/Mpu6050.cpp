
#include "Mpu6050.h"
#include <cmath>

// ======================================================
// THE HIVE - V8.2.0
// DRIVER MPU6050
//
// Recursos:
// - Escala de +/-4 g
// - Sensibilidade de 8192 LSB/g
// - Aquisicao nominal de 1000 Hz
// - DLPF de aproximadamente 184 Hz
// - Validacao dos registradores
// - Armazenamento dos dados brutos
// - Deteccao de proximidade da saturacao
// - Correcao individual dos tres eixos
// - Suporte a calibracao em seis posicoes
// ======================================================

// ======================================================
// REGISTRADORES DO MPU6050
// ======================================================

namespace {

constexpr uint8_t REG_SMPLRT_DIV   = 0x19;
constexpr uint8_t REG_CONFIG       = 0x1A;
constexpr uint8_t REG_ACCEL_CONFIG = 0x1C;
constexpr uint8_t REG_ACCEL_XOUT_H = 0x3B;
constexpr uint8_t REG_PWR_MGMT_1   = 0x6B;
constexpr uint8_t REG_WHO_AM_I     = 0x75;

}

// ======================================================
// VERIFICACAO DE DISPOSITIVO I2C
// ======================================================

bool Mpu6050::present_(uint8_t addr) {

    Wire.beginTransmission(addr);

    return Wire.endTransmission() == 0;
}

// ======================================================
// ESCRITA DE REGISTRADOR
// ======================================================

bool Mpu6050::writeReg_(
    uint8_t r,
    uint8_t v
) {

    Wire.beginTransmission(addr_);

    Wire.write(r);
    Wire.write(v);

    return Wire.endTransmission() == 0;
}

// ======================================================
// LEITURA DE REGISTRADORES
// ======================================================

bool Mpu6050::readBytes_(
    uint8_t r,
    uint8_t* d,
    size_t n
) {

    if (d == nullptr || n == 0) {
        return false;
    }

    Wire.beginTransmission(addr_);
    Wire.write(r);

    if (Wire.endTransmission(false) != 0) {
        return false;
    }

    const size_t got = Wire.requestFrom(
        (int)addr_,
        (int)n,
        true
    );

    if (got != n) {

        while (Wire.available()) {
            Wire.read();
        }

        return false;
    }

    for (size_t i = 0; i < n; ++i) {

        if (!Wire.available()) {
            return false;
        }

        d[i] = uint8_t(Wire.read());
    }

    return true;
}

// ======================================================
// INICIALIZACAO DO MPU6050
// ======================================================

bool Mpu6050::begin() {

    const uint8_t candidates[2] = {
        0x68,
        0x69
    };

    bool found = false;

    // --------------------------------------------------
    // IDENTIFICACAO DO ENDERECO I2C
    // --------------------------------------------------

    for (uint8_t a : candidates) {

        if (!present_(a)) {
            continue;
        }

        addr_ = a;

        uint8_t v = 0;

        if (
            readBytes_(REG_WHO_AM_I, &v, 1) &&
            (v == 0x68 || v == 0x69)
        ) {

            who_ = v;
            found = true;

            break;
        }
    }

    if (!found) {

        Serial.println(
            F("[MPU6050] ERRO: sensor nao encontrado.")
        );

        return false;
    }

    // --------------------------------------------------
    // CONFIGURACAO DO CLOCK
    //
    // PLL utilizando o giroscopio X como referencia.
    // --------------------------------------------------

    if (!writeReg_(REG_PWR_MGMT_1, 0x01)) {

        Serial.println(
            F("[MPU6050] ERRO: configuracao do clock.")
        );

        return false;
    }

    delay(50);

    // --------------------------------------------------
    // FREQUENCIA INTERNA DE AMOSTRAGEM
    //
    // Fs = 1000 / (1 + SMPLRT_DIV)
    //
    // SMPLRT_DIV = 0
    // Fs nominal = 1000 Hz
    // --------------------------------------------------

    if (!writeReg_(
        REG_SMPLRT_DIV,
        Config::MPU_SAMPLE_RATE_DIV
    )) {

        Serial.println(
            F("[MPU6050] ERRO: configuracao da amostragem.")
        );

        return false;
    }

    // --------------------------------------------------
    // FILTRO PASSA-BAIXA DIGITAL
    //
    // DLPF_CFG = 1
    // Banda do acelerometro ~184 Hz
    // --------------------------------------------------

    if (!writeReg_(
        REG_CONFIG,
        Config::MPU_DLPF_CFG
    )) {

        Serial.println(
            F("[MPU6050] ERRO: configuracao do DLPF.")
        );

        return false;
    }

    // --------------------------------------------------
    // ESCALA DO ACELEROMETRO
    //
    // AFS_SEL = 1
    // Escala = +/-4 g
    // Sensibilidade = 8192 LSB/g
    // --------------------------------------------------

    if (!writeReg_(
        REG_ACCEL_CONFIG,
        Config::ACCEL_CONFIG_REG
    )) {

        Serial.println(
            F("[MPU6050] ERRO: configuracao da escala.")
        );

        return false;
    }

    // Aguarda estabilizacao apos configuracao.

    delay(100);

    // ==================================================
    // VALIDACAO DOS REGISTRADORES
    // ==================================================

    uint8_t scaleReg = 0;
    uint8_t dlpfReg = 0;
    uint8_t rateReg = 0;

    if (!readBytes_(
        REG_ACCEL_CONFIG,
        &scaleReg,
        1
    )) {

        return false;
    }

    if (!readBytes_(
        REG_CONFIG,
        &dlpfReg,
        1
    )) {

        return false;
    }

    if (!readBytes_(
        REG_SMPLRT_DIV,
        &rateReg,
        1
    )) {

        return false;
    }

    // --------------------------------------------------
    // CONFIRMACAO DA ESCALA
    // --------------------------------------------------

    if (
        (scaleReg & 0x18) !=
        Config::ACCEL_CONFIG_REG
    ) {

        Serial.println(
            F("[MPU6050] ERRO: escala incorreta.")
        );

        return false;
    }

    // --------------------------------------------------
    // CONFIRMACAO DO FILTRO DIGITAL
    // --------------------------------------------------

    if (
        (dlpfReg & 0x07) !=
        Config::MPU_DLPF_CFG
    ) {

        Serial.println(
            F("[MPU6050] ERRO: DLPF incorreto.")
        );

        return false;
    }

    // --------------------------------------------------
    // CONFIRMACAO DO DIVISOR DE AMOSTRAGEM
    // --------------------------------------------------

    if (
        rateReg !=
        Config::MPU_SAMPLE_RATE_DIV
    ) {

        Serial.println(
            F("[MPU6050] ERRO: divisor incorreto.")
        );

        return false;
    }

    const float nominalSampleRate =
        1000.0f /
        (1.0f + float(rateReg));

    // ==================================================
    // DIAGNOSTICO SERIAL
    // ==================================================

    Serial.println(
        F("========================================")
    );

    Serial.println(
        F("[MPU6050] INICIALIZACAO OK")
    );

    Serial.printf(
        "[MPU6050] Endereco I2C: 0x%02X\n",
        addr_
    );

    Serial.printf(
        "[MPU6050] WHO_AM_I: 0x%02X\n",
        who_
    );

    Serial.printf(
        "[MPU6050] Escala: +/-%.0f g\n",
        Config::ACCEL_RANGE_G
    );

    Serial.printf(
        "[MPU6050] Sensibilidade: %.0f LSB/g\n",
        Config::ACCEL_LSB_PER_G
    );

    Serial.printf(
        "[MPU6050] Resolucao nominal: %.6f mg/LSB\n",
        1000.0f /
        Config::ACCEL_LSB_PER_G
    );

    Serial.printf(
        "[MPU6050] Fs interna nominal: %.2f Hz\n",
        nominalSampleRate
    );

    Serial.printf(
        "[MPU6050] ACCEL_CONFIG: 0x%02X\n",
        scaleReg
    );

    Serial.printf(
        "[MPU6050] DLPF_CONFIG: 0x%02X\n",
        dlpfReg
    );

    Serial.printf(
        "[MPU6050] SMPLRT_DIV: 0x%02X\n",
        rateReg
    );

    Serial.println(
        F("[MPU6050] DLPF: aproximadamente 184 Hz")
    );

    // --------------------------------------------------
    // DIAGNOSTICO DE SATURACAO
    // --------------------------------------------------

    Serial.printf(
        "[MPU6050] Limite de alerta: +/-%.4f g\n",

        Config::ACCEL_RANGE_G *
        Config::ACCEL_SATURATION_RATIO
    );

    // --------------------------------------------------
    // DIAGNOSTICO DOS COEFICIENTES NOMINAIS
    // --------------------------------------------------

    Serial.printf(
        "[CAL] Offset nominal X/Y/Z: "
        "%.6f / %.6f / %.6f g\n",

        Config::ACCEL_OFFSET_X_G,
        Config::ACCEL_OFFSET_Y_G,
        Config::ACCEL_OFFSET_Z_G
    );

    Serial.printf(
        "[CAL] Ganho nominal X/Y/Z: "
        "%.6f / %.6f / %.6f\n",

        Config::ACCEL_GAIN_X,
        Config::ACCEL_GAIN_Y,
        Config::ACCEL_GAIN_Z
    );

    Serial.println(
        F("[MPU6050] Campos RAW habilitados.")
    );

    Serial.println(
        F("[MPU6050] Deteccao de saturacao habilitada.")
    );

    Serial.println(
        F("========================================")
    );

    return true;
}

// ======================================================
// AQUISICAO DA ACELERACAO
// ======================================================

bool Mpu6050::read(AccelSample& s) {

    // Inicializa todos os campos da amostra.
    s = AccelSample{};

    uint8_t b[6];

    if (!readBytes_(
        REG_ACCEL_XOUT_H,
        b,
        sizeof(b)
    )) {

        return false;
    }

    // ==================================================
    // CONVERSAO DOS REGISTRADORES DE 16 BITS
    // ==================================================

    const int16_t rx =
        (int16_t)(
            (uint16_t(b[0]) << 8) |
            b[1]
        );

    const int16_t ry =
        (int16_t)(
            (uint16_t(b[2]) << 8) |
            b[3]
        );

    const int16_t rz =
        (int16_t)(
            (uint16_t(b[4]) << 8) |
            b[5]
        );

    // ==================================================
    // ARMAZENAMENTO DOS DADOS BRUTOS
    //
    // CORRECAO IMPORTANTE:
    // Estes campos sao utilizados pelo comando RAW
    // e pela calibracao em seis posicoes.
    // ==================================================

    s.rawX = rx;
    s.rawY = ry;
    s.rawZ = rz;

    // ==================================================
    // DETECCAO DE PROXIMIDADE DA SATURACAO
    //
    // Limite digital de 16 bits: 32768
    //
    // Para 98% da escala:
    // 32768 * 0.98 = 32112.64 LSB
    //
    // Equivalente a aproximadamente +/-3.92 g
    // ==================================================

    const float saturationLimit =
        32768.0f *
        Config::ACCEL_SATURATION_RATIO;

    s.saturated =

        fabsf(float(rx)) >= saturationLimit ||

        fabsf(float(ry)) >= saturationLimit ||

        fabsf(float(rz)) >= saturationLimit;

    // ==================================================
    // CONVERSAO DOS DADOS BRUTOS PARA g
    //
    // a = RAW / sensibilidade
    //
    // Para +/-4 g:
    // a = RAW / 8192
    // ==================================================

    const float scale =
        Config::ACCEL_SCALE_CORRECTION /
        Config::ACCEL_LSB_PER_G;

    const float rawX =
        float(rx) * scale;

    const float rawY =
        float(ry) * scale;

    const float rawZ =
        float(rz) * scale;

    // ==================================================
    // CORRECAO INDIVIDUAL DOS EIXOS
    //
    // a_corr = (a_med - offset) * ganho
    //
    // Os coeficientes do Config.h devem permanecer
    // neutros quando a calibracao persistente do
    // arquivo principal for utilizada.
    // ==================================================

    s.x = (
        rawX -
        Config::ACCEL_OFFSET_X_G
    ) * Config::ACCEL_GAIN_X;

    s.y = (
        rawY -
        Config::ACCEL_OFFSET_Y_G
    ) * Config::ACCEL_GAIN_Y;

    s.z = (
        rawZ -
        Config::ACCEL_OFFSET_Z_G
    ) * Config::ACCEL_GAIN_Z;

    // ==================================================
    // VALIDACAO NUMERICA
    // ==================================================

    if (
        !std::isfinite(s.x) ||
        !std::isfinite(s.y) ||
        !std::isfinite(s.z)
    ) {

        return false;
    }

    return true;
}
