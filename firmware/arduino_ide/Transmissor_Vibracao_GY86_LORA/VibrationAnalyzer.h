
#pragma once

#include <Arduino.h>
#include "Config.h"
#include "LoraProtocol.h"

// ======================================================
// THE HIVE - V8.2.0
// ESTRUTURA DO ANALISADOR DE VIBRACAO
// ======================================================

struct VibrationFrame {

    // ==================================================
    // VALIDACAO DA MEDICAO
    // ==================================================

    bool valid = false;

    // Validade do pico espectral
    // Nao garante que seja a fundamental de rotacao
    bool frequency_valid = false;

    // ==================================================
    // ACELERACAO
    // ==================================================

    // RMS individual dos eixos X, Y e Z em g
    float rms_g[3]{};

    // RMS vetorial dos tres eixos em g
    float rms_vector_g = 0.0f;

    // Pico vetorial de aceleracao em g
    float peak_g = 0.0f;

    // RMS da aceleracao na banda espectral analisada
    float spectral_rms_g = 0.0f;

    // ==================================================
    // VELOCIDADE E DESLOCAMENTO
    // ==================================================

    // Velocidade RMS em mm/s
    float velocity_rms_mm_s = 0.0f;

    // Deslocamento RMS em micrometros
    float displacement_rms_um = 0.0f;

    // ==================================================
    // FREQUENCIAS DOMINANTES
    // ==================================================

    // Frequencia principal interpolada em Hz
    float dominant_hz = 0.0f;

    // Frequencias secundarias em Hz
    float peak2_hz = 0.0f;
    float peak3_hz = 0.0f;

    // ==================================================
    // QUALIDADE ESPECTRAL
    // ==================================================

    // Relacao estimada pico/fundo espectral em dB
    float peak_snr_db = 0.0f;

    // Concentracao de energia do pico dominante (%)
    // Nao representa probabilidade estatistica de acerto
    float spectral_confidence_pct = 0.0f;

    // ==================================================
    // INDICADORES DE VIBRACAO
    // ==================================================

    // Fator de crista = pico / RMS
    float crest_factor = 0.0f;

    // Eixo de maior contribuicao espectral
    // 0 = X
    // 1 = Y
    // 2 = Z
    uint8_t dominant_axis = 0;

    // Distribuicao percentual de energia por banda
    float band_percent[NgProto::VIB_BANDS]{};
};

// ======================================================
// CLASSE DO ANALISADOR DE VIBRACAO
// ======================================================

class VibrationAnalyzer {

public:

    // Analise completa das amostras dos tres eixos
    bool analyze(
        const float* x,
        const float* y,
        const float* z,
        size_t n,
        VibrationFrame& out
    );

private:

    // ==================================================
    // ESPECTRO INDIVIDUAL DE UM EIXO
    // ==================================================

    struct AxisSpectrum {

        // Potencia da aceleracao em (m/s^2)^2
        double accelPower = 0.0;

        // Potencia da velocidade em (m/s)^2
        double velocityPower = 0.0;

        // Potencia do deslocamento em m^2
        double displacementPower = 0.0;

        // Potencia individual de cada banda
        double bandPower[NgProto::VIB_BANDS]{};

        // Maior potencia espectral encontrada
        float maxPower = 0.0f;

        // Indice do bin de maior potencia
        size_t maxBin = 0;
    };

    // ==================================================
    // BUFFERS DA TRANSFORMADA RAPIDA DE FOURIER
    // ==================================================

    // Componente real da FFT
    float real_[Config::FFT_SIZE]{};

    // Componente imaginaria da FFT
    float imag_[Config::FFT_SIZE]{};

    // Potencia espectral individual
    float power_[Config::FFT_SIZE / 2]{};

    // Soma das potencias dos tres eixos
    float combinedPower_[Config::FFT_SIZE / 2]{};

    // Buffer auxiliar para preservar o espectro combinado
    // durante a identificacao do eixo dominante
    float combinedBackup_[Config::FFT_SIZE / 2]{};

    // ==================================================
    // PROCESSAMENTO MATEMATICO
    // ==================================================

    // FFT Radix-2
    void fft_();

    // Calculo do espectro individual de um eixo
    AxisSpectrum spectrumAxis_(
        const float* src,
        float mean
    );

    // Identificacao dos tres principais picos
    void findTopPeaks_(
        float& p1,
        float& p2,
        float& p3
    ) const;

    // Interpolacao log-parabolica da frequencia
    float interpolatePeak_(
        size_t k
    ) const;

    // Avaliacao da qualidade do espectro
    void spectralQuality_(
        VibrationFrame& out
    ) const;

    // Identificacao da banda de frequencia
    static uint8_t band_(
        float hz
    );
};

