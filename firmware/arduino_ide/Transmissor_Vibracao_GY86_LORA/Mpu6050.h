
#pragma once

#include <Arduino.h>
#include <Wire.h>
#include "Config.h"

// ======================================================
// THE HIVE - V8.2.0
// DRIVER MPU6050
// ======================================================

// Estrutura de uma amostra de aceleracao
struct AccelSample {

    // Aceleracao calibrada em g
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    // Valores digitais brutos de 16 bits
    int16_t rawX = 0;
    int16_t rawY = 0;
    int16_t rawZ = 0;

    // Indicador de proximidade da saturacao
    bool saturated = false;
};

// ======================================================
// CLASSE DO ACELEROMETRO
// ======================================================

class Mpu6050 {

public:

    // Inicializacao do sensor
    bool begin();

    // Leitura e calibracao dos tres eixos
    bool read(AccelSample& s);

    // Identificacao do dispositivo
    uint8_t whoAmI() const {
        return who_;
    }

    // Endereco I2C detectado
    uint8_t address() const {
        return addr_;
    }

private:

    // Identificacao interna
    uint8_t who_ = 0;

    // Endereco I2C
    uint8_t addr_ = Config::MPU_ADDR;

    // Escrita de registradores
    bool writeReg_(
        uint8_t reg,
        uint8_t value
    );

    // Leitura de registradores
    bool readBytes_(
        uint8_t reg,
        uint8_t* dst,
        size_t n
    );

    // Verificacao da comunicacao I2C
    bool present_(
        uint8_t addr
    );
};
