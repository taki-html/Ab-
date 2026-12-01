
#pragma once

#include <Arduino.h>
#include "Config.h"
#include "LoraProtocol.h"
#include "VibrationAnalyzer.h"

// ======================================================
// THE HIVE - V8.2.0
// PERFIL ESTATISTICO DE VIBRACAO
// ======================================================

class VibrationProfile {

public:

    void begin();

    void startLearning();

    void observe(
        const VibrationFrame& f
    );

    bool saveLearning();

    void reset();

    void print() const;

    bool isLearning() const {
        return learning_;
    }

    uint8_t evaluate(
        const VibrationFrame& f
    ) const;

private:

    // ==================================================
    // PERFIL ARMAZENADO NA MEMORIA NVS
    // ==================================================

    struct Baseline {

        uint32_t magic = 0;

        // Quantidade de janelas utilizadas
        uint32_t windowCount = 0;

        // Quantidade de frequencias confiaveis
        uint32_t frequencyCount = 0;

        // Quantidade de espectros validos
        uint32_t spectralCount = 0;

        // Velocidade em mm/s
        float velMean = 0.0f;
        float velStd = 0.0f;

        // Deslocamento em micrometros
        float dispMean = 0.0f;
        float dispStd = 0.0f;

        // Frequencia em Hz
        float hzMean = 0.0f;
        float hzStd = 0.0f;

        // Distribuicao percentual das bandas
        float bands[NgProto::VIB_BANDS]{};
    };

    Baseline b_{};

    // ==================================================
    // ESTADO DO APRENDIZADO
    // ==================================================

    bool available_ = false;

    bool learning_ = false;

    // Janelas validas
    uint32_t n_ = 0;

    // Frequencias validas
    uint32_t hzN_ = 0;

    // Espectros validos
    uint32_t spectralN_ = 0;

    // Janelas rejeitadas
    uint32_t rejected_ = 0;

    // ==================================================
    // ESTATISTICA INCREMENTAL DE WELFORD
    // ==================================================

    // Velocidade
    double velMean_ = 0.0;
    double velM2_ = 0.0;

    // Deslocamento
    double dispMean_ = 0.0;
    double dispM2_ = 0.0;

    // Frequencia dominante
    double hzMean_ = 0.0;
    double hzM2_ = 0.0;

    // Soma das distribuicoes espectrais
    double bandSum_[NgProto::VIB_BANDS]{};

    // ==================================================
    // VALIDACAO INTERNA
    // ==================================================

    bool validateBaseline_(
        const Baseline& b
    ) const;
};

