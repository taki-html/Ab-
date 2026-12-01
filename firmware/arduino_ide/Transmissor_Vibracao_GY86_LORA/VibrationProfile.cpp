
#include "VibrationProfile.h"
#include <Preferences.h>
#include <cmath>
#include <cstring>

// ======================================================
// THE HIVE - V8.2.0
// APRENDIZADO E CLASSIFICACAO DE VIBRACOES
// ======================================================

namespace {

constexpr uint32_t MAGIC = 0x56494232u;
constexpr char NVS_NAMESPACE[] = "vib_base82";
constexpr char NVS_KEY[] = "b";

constexpr float EPSILON = 1e-9f;

// ======================================================
// ALGORITMO DE WELFORD
//
// Atualizacao incremental da media e variancia.
//
// delta = x - media_anterior
// media = media_anterior + delta/n
// M2 = M2_anterior + delta*(x-media)
// ======================================================

void updateStats(
    double value,
    uint32_t count,
    double& mean,
    double& m2
) {

    const double delta =
        value - mean;

    mean +=
        delta / double(count);

    const double delta2 =
        value - mean;

    m2 +=
        delta * delta2;
}

// ======================================================
// DESVIO PADRAO AMOSTRAL
// ======================================================

float sampleStd(
    double m2,
    uint32_t count
) {

    if (count < 2) {
        return 0.0f;
    }

    const double variance =
        fmax(
            0.0,
            m2 / double(count - 1)
        );

    return float(sqrt(variance));
}

// ======================================================
// VALIDACAO DE GRANDEZAS FISICAS
// ======================================================

bool validPositive(float value) {

    return
        std::isfinite(value) &&
        value >= 0.0f;
}

}

// ======================================================
// VALIDACAO DA BASELINE
// ======================================================

bool VibrationProfile::validateBaseline_(
    const Baseline& b
) const {

    if (b.magic != MAGIC) {
        return false;
    }

    if (
        b.windowCount <
        Config::BASELINE_MIN_WINDOWS
    ) {
        return false;
    }

    if (
        !validPositive(b.velMean) ||
        !validPositive(b.velStd) ||
        !validPositive(b.dispMean) ||
        !validPositive(b.dispStd) ||
        !validPositive(b.hzMean) ||
        !validPositive(b.hzStd)
    ) {
        return false;
    }

    if (
        b.frequencyCount > b.windowCount ||
        b.spectralCount > b.windowCount
    ) {
        return false;
    }

    if (b.frequencyCount > 0) {

        if (
            b.hzMean < Config::ANALYSIS_MIN_HZ ||
            b.hzMean > Config::ANALYSIS_MAX_HZ
        ) {
            return false;
        }
    }

    double bandTotal = 0.0;

    for (
        uint8_t i = 0;
        i < NgProto::VIB_BANDS;
        ++i
    ) {

        if (
            !validPositive(b.bands[i]) ||
            b.bands[i] > 100.01f
        ) {
            return false;
        }

        bandTotal += b.bands[i];
    }

    if (
        b.spectralCount > 0 &&
        fabs(bandTotal - 100.0) > 1.0
    ) {
        return false;
    }

    return true;
}

// ======================================================
// CARREGAMENTO DA BASELINE
// ======================================================

void VibrationProfile::begin() {

    available_ = false;
    learning_ = false;

    b_ = Baseline{};

    Preferences p;

    if (p.begin(NVS_NAMESPACE, true)) {

        if (
            p.getBytesLength(NVS_KEY) ==
            sizeof(Baseline)
        ) {

            Baseline loaded{};

            const size_t bytesRead =
                p.getBytes(
                    NVS_KEY,
                    &loaded,
                    sizeof(loaded)
                );

            if (
                bytesRead == sizeof(loaded) &&
                validateBaseline_(loaded)
            ) {

                b_ = loaded;
                available_ = true;

                Serial.println(
                    F("[BASE] Perfil V8.2 carregado.")
                );

            } else {

                Serial.println(
                    F("[BASE] Perfil invalido.")
                );
            }
        }

        p.end();
    }

    if (!available_) {

        Serial.println(
            F("[BASE] Nenhum perfil V8.2 valido.")
        );
    }

    print();
}

// ======================================================
// INICIO DO APRENDIZADO
// ======================================================

void VibrationProfile::startLearning() {

    learning_ = true;

    n_ = 0;
    hzN_ = 0;
    spectralN_ = 0;

    rejected_ = 0;

    velMean_ = 0.0;
    velM2_ = 0.0;

    dispMean_ = 0.0;
    dispM2_ = 0.0;

    hzMean_ = 0.0;
    hzM2_ = 0.0;

    memset(
        bandSum_,
        0,
        sizeof(bandSum_)
    );

    Serial.println(
        F("[BASE] Aprendizado iniciado.")
    );

    Serial.println(
        F("[BASE] Mantenha a maquina saudavel "
          "em regime normal e estavel.")
    );

    Serial.printf(
        "[BASE] Minimo: %lu janelas validas.\n",
        (unsigned long)
        Config::BASELINE_MIN_WINDOWS
    );
}

// ======================================================
// OBSERVACAO DE UMA NOVA JANELA
// ======================================================

void VibrationProfile::observe(
    const VibrationFrame& f
) {

    if (!learning_) {
        return;
    }

    // ----------------------------------------------
    // VALIDACAO DAS MEDICOES
    // ----------------------------------------------

    if (
        !f.valid ||
        !validPositive(f.rms_vector_g) ||
        !validPositive(f.velocity_rms_mm_s) ||
        !validPositive(f.displacement_rms_um)
    ) {

        ++rejected_;

        return;
    }

    // ----------------------------------------------
    // VELOCIDADE E DESLOCAMENTO
    // ----------------------------------------------

    ++n_;

    updateStats(
        f.velocity_rms_mm_s,
        n_,
        velMean_,
        velM2_
    );

    updateStats(
        f.displacement_rms_um,
        n_,
        dispMean_,
        dispM2_
    );

    // ----------------------------------------------
    // APRENDIZADO DA FREQUENCIA
    //
    // Somente utilizar picos espectrais confiaveis.
    // ----------------------------------------------

    if (
        f.frequency_valid &&
        std::isfinite(f.dominant_hz) &&
        f.dominant_hz >= Config::ANALYSIS_MIN_HZ &&
        f.dominant_hz <= Config::ANALYSIS_MAX_HZ
    ) {

        ++hzN_;

        updateStats(
            f.dominant_hz,
            hzN_,
            hzMean_,
            hzM2_
        );
    }

    // ----------------------------------------------
    // VALIDACAO DA DISTRIBUICAO ESPECTRAL
    // ----------------------------------------------

    bool bandsValid = true;

    double total = 0.0;

    for (
        uint8_t i = 0;
        i < NgProto::VIB_BANDS;
        ++i
    ) {

        if (
            !validPositive(f.band_percent[i]) ||
            f.band_percent[i] > 100.01f
        ) {

            bandsValid = false;

            break;
        }

        total += f.band_percent[i];
    }

    // Evita aprender uma distribuicao percentual
    // baseada apenas no ruido residual.

    if (
        bandsValid &&
        f.frequency_valid &&
        fabs(total - 100.0) <= 1.0
    ) {

        ++spectralN_;

        for (
            uint8_t i = 0;
            i < NgProto::VIB_BANDS;
            ++i
        ) {

            bandSum_[i] +=
                f.band_percent[i];
        }
    }

    // ----------------------------------------------
    // DIAGNOSTICO PERIODICO
    // ----------------------------------------------

    if (n_ % 10 == 0) {

        Serial.printf(
            "[BASE] Janelas=%lu | "
            "freq_validas=%lu | "
            "espectros_validos=%lu | "
            "rejeitadas=%lu\n",

            (unsigned long)n_,
            (unsigned long)hzN_,
            (unsigned long)spectralN_,
            (unsigned long)rejected_
        );
    }
}

// ======================================================
// SALVAMENTO DO APRENDIZADO
// ======================================================

bool VibrationProfile::saveLearning() {

    if (!learning_) {

        Serial.println(
            F("[BASE] Aprendizado nao iniciado.")
        );

        return false;
    }

    if (
        n_ <
        Config::BASELINE_MIN_WINDOWS
    ) {

        Serial.printf(
            "[BASE] Janelas insuficientes: "
            "%lu/%lu\n",

            (unsigned long)n_,

            (unsigned long)
            Config::BASELINE_MIN_WINDOWS
        );

        return false;
    }

    // ----------------------------------------------
    // CONSTRUCAO DE UM NOVO PERFIL
    //
    // O perfil atual permanece na RAM ate
    // a confirmacao da gravacao.
    // ----------------------------------------------

    Baseline candidate{};

    candidate.magic = MAGIC;

    candidate.windowCount = n_;
    candidate.frequencyCount = hzN_;
    candidate.spectralCount = spectralN_;

    // VELOCIDADE

    candidate.velMean =
        float(velMean_);

    candidate.velStd =
        sampleStd(
            velM2_,
            n_
        );

    // DESLOCAMENTO

    candidate.dispMean =
        float(dispMean_);

    candidate.dispStd =
        sampleStd(
            dispM2_,
            n_
        );

    // FREQUENCIA

    if (hzN_ > 0) {

        candidate.hzMean =
            float(hzMean_);

        candidate.hzStd =
            sampleStd(
                hzM2_,
                hzN_
            );
    }

    // DISTRIBUICAO ESPECTRAL

    if (spectralN_ > 0) {

        for (
            uint8_t i = 0;
            i < NgProto::VIB_BANDS;
            ++i
        ) {

            candidate.bands[i] =
                float(
                    bandSum_[i] /
                    double(spectralN_)
                );
        }
    }

    // ----------------------------------------------
    // VALIDACAO ANTES DE GRAVAR
    // ----------------------------------------------

    if (!validateBaseline_(candidate)) {

        Serial.println(
            F("[BASE] ERRO: perfil inconsistente.")
        );

        return false;
    }

    // ----------------------------------------------
    // GRAVACAO NA MEMORIA NVS
    // ----------------------------------------------

    Preferences p;

    if (!p.begin(NVS_NAMESPACE, false)) {

        Serial.println(
            F("[BASE] ERRO ao abrir NVS.")
        );

        return false;
    }

    const size_t written =
        p.putBytes(
            NVS_KEY,
            &candidate,
            sizeof(candidate)
        );

    if (written != sizeof(candidate)) {

        p.end();

        Serial.println(
            F("[BASE] ERRO ao gravar perfil.")
        );

        return false;
    }

    // ----------------------------------------------
    // VERIFICACAO DA GRAVACAO
    // ----------------------------------------------

    Baseline verified{};

    const size_t bytesRead =
        p.getBytes(
            NVS_KEY,
            &verified,
            sizeof(verified)
        );

    p.end();

    if (
        bytesRead != sizeof(verified) ||
        !validateBaseline_(verified) ||
        memcmp(
            &candidate,
            &verified,
            sizeof(candidate)
        ) != 0
    ) {

        Serial.println(
            F("[BASE] ERRO na verificacao NVS.")
        );

        return false;
    }

    // ----------------------------------------------
    // ATIVACAO DO NOVO PERFIL
    // ----------------------------------------------

    b_ = verified;

    available_ = true;
    learning_ = false;

    Serial.println(
        F("[BASE] Perfil V8.2 salvo e verificado.")
    );

    print();

    return true;
}

// ======================================================
// RESET DA BASELINE
// ======================================================

void VibrationProfile::reset() {

    Preferences p;

    if (!p.begin(NVS_NAMESPACE, false)) {

        Serial.println(
            F("[BASE] ERRO ao abrir NVS.")
        );

        return;
    }

    bool removed = true;

    if (p.isKey(NVS_KEY)) {
        removed = p.remove(NVS_KEY);
    }

    p.end();

    if (!removed) {

        Serial.println(
            F("[BASE] ERRO ao remover perfil.")
        );

        return;
    }

    available_ = false;
    learning_ = false;

    b_ = Baseline{};

    n_ = 0;
    hzN_ = 0;
    spectralN_ = 0;
    rejected_ = 0;

    velMean_ = 0.0;
    velM2_ = 0.0;

    dispMean_ = 0.0;
    dispM2_ = 0.0;

    hzMean_ = 0.0;
    hzM2_ = 0.0;

    memset(
        bandSum_,
        0,
        sizeof(bandSum_)
    );

    Serial.println(
        F("[BASE] Perfil V8.2 removido.")
    );
}

// ======================================================
// EXIBICAO DO PERFIL
// ======================================================

void VibrationProfile::print() const {

    Serial.println(
        F("========================================")
    );

    Serial.println(
        F("[BASE] PERFIL DE VIBRACAO V8.2")
    );

    Serial.printf(
        "[BASE] Disponivel: %s\n",
        available_ ? "SIM" : "NAO"
    );

    Serial.printf(
        "[BASE] Aprendizado: %s\n",
        learning_ ? "ATIVO" : "INATIVO"
    );

    if (learning_) {

        Serial.printf(
            "[BASE] Janelas=%lu | "
            "freq_validas=%lu | "
            "espectros_validos=%lu | "
            "rejeitadas=%lu\n",

            (unsigned long)n_,
            (unsigned long)hzN_,
            (unsigned long)spectralN_,
            (unsigned long)rejected_
        );
    }

    if (available_) {

        Serial.printf(
            "[BASE] Janelas salvas: %lu\n",
            (unsigned long)b_.windowCount
        );

        Serial.printf(
            "[BASE] Velocidade: "
            "%.4f +/- %.4f mm/s\n",

            b_.velMean,
            b_.velStd
        );

        Serial.printf(
            "[BASE] Deslocamento: "
            "%.4f +/- %.4f um\n",

            b_.dispMean,
            b_.dispStd
        );

        if (
            b_.frequencyCount >=
            Config::BASELINE_MIN_WINDOWS
        ) {

            Serial.printf(
                "[BASE] Frequencia: "
                "%.4f +/- %.4f Hz\n",

                b_.hzMean,
                b_.hzStd
            );

        } else {

            Serial.println(
                F("[BASE] Frequencia: "
                  "referencia insuficiente.")
            );
        }

        Serial.printf(
            "[BASE] Frequencias validas: %lu\n",
            (unsigned long)b_.frequencyCount
        );

        Serial.printf(
            "[BASE] Espectros validos: %lu\n",
            (unsigned long)b_.spectralCount
        );

        if (b_.spectralCount > 0) {

            for (
                uint8_t i = 0;
                i < NgProto::VIB_BANDS;
                ++i
            ) {

                Serial.printf(
                    "[BASE] Banda %u: %.3f %%\n",
                    unsigned(i + 1),
                    b_.bands[i]
                );
            }
        }
    }

    // ----------------------------------------------
    // REFERENCIA DO FABRICANTE
    // ----------------------------------------------

    if (
        Config::MANUFACTURER_REFERENCE_AVAILABLE
    ) {

        Serial.printf(
            "[REF] RPM nominal: %.0f\n",
            Config::MANUFACTURER_NOMINAL_RPM
        );

        Serial.printf(
            "[REF] Velocidade maxima: %.3f mm/s\n",
            Config::MANUFACTURER_MAX_VELOCITY_MM_S
        );

        Serial.printf(
            "[REF] Deslocamento maximo: %.3f um\n",
            Config::MANUFACTURER_MAX_DISPLACEMENT_UM
        );

    } else {

        Serial.println(
            F("[REF] Referencia oficial indisponivel.")
        );
    }

    Serial.println(
        F("========================================")
    );
}

// ======================================================
// CLASSIFICACAO DA CONDICAO DA MAQUINA
// ======================================================

uint8_t VibrationProfile::evaluate(
    const VibrationFrame& f
) const {

    // ----------------------------------------------
    // VALIDACAO DA MEDICAO
    // ----------------------------------------------

    if (
        !f.valid ||
        !validPositive(f.velocity_rms_mm_s) ||
        !validPositive(f.displacement_rms_um)
    ) {

        // O codigo principal deve impedir a
        // transmissao de janelas invalidas.

        return NgProto::VIB_NO_BASELINE;
    }

    // ----------------------------------------------
    // LIMITES OFICIAIS DO FABRICANTE
    // ----------------------------------------------

    if (
        Config::MANUFACTURER_REFERENCE_AVAILABLE
    ) {

        if (
            Config::MANUFACTURER_MAX_VELOCITY_MM_S > 0 &&
            f.velocity_rms_mm_s >
            Config::MANUFACTURER_MAX_VELOCITY_MM_S
        ) {

            return NgProto::VIB_ANOMALY;
        }

        if (
            Config::MANUFACTURER_MAX_DISPLACEMENT_UM > 0 &&
            f.displacement_rms_um >
            Config::MANUFACTURER_MAX_DISPLACEMENT_UM
        ) {

            return NgProto::VIB_ANOMALY;
        }
    }

    // ----------------------------------------------
    // AUSENCIA DE REFERENCIA
    // ----------------------------------------------

    if (!available_) {

        return NgProto::VIB_NO_BASELINE;
    }

    // ----------------------------------------------
    // PROTECAO CONTRA DIVISAO POR ZERO
    // ----------------------------------------------

    const float vs =
        fmaxf(
            EPSILON,
            fmaxf(
                b_.velStd,
                Config::VEL_STD_FLOOR
            )
        );

    const float ds =
        fmaxf(
            EPSILON,
            fmaxf(
                b_.dispStd,
                Config::DISP_STD_FLOOR
            )
        );

    const float hs =
        fmaxf(
            EPSILON,
            fmaxf(
                b_.hzStd,
                Config::HZ_STD_FLOOR
            )
        );

    // ----------------------------------------------
    // Z-SCORE DE VELOCIDADE
    // ----------------------------------------------

    const float zv =
        fabsf(
            f.velocity_rms_mm_s -
            b_.velMean
        ) / vs;

    // ----------------------------------------------
    // Z-SCORE DE DESLOCAMENTO
    // ----------------------------------------------

    const float zd =
        fabsf(
            f.displacement_rms_um -
            b_.dispMean
        ) / ds;

    // ----------------------------------------------
    // Z-SCORE DE FREQUENCIA
    //
    // Somente se houver frequencia confiavel
    // e quantidade suficiente de referencias.
    // ----------------------------------------------

    float zh = 0.0f;

    const bool compareFrequency =
        f.frequency_valid &&
        std::isfinite(f.dominant_hz) &&
        f.dominant_hz >= Config::ANALYSIS_MIN_HZ &&
        f.dominant_hz <= Config::ANALYSIS_MAX_HZ &&
        b_.frequencyCount >=
        Config::BASELINE_MIN_WINDOWS;

    if (compareFrequency) {

        zh =
            fabsf(
                f.dominant_hz -
                b_.hzMean
            ) / hs;
    }

    // ----------------------------------------------
    // DISTANCIA DA DISTRIBUICAO ESPECTRAL
    // ----------------------------------------------

    float dist = 0.0f;

    bool compareSpectrum =
        f.frequency_valid &&
        b_.spectralCount >=
        Config::BASELINE_MIN_WINDOWS;

    if (compareSpectrum) {

        double total = 0.0;

        for (
            uint8_t i = 0;
            i < NgProto::VIB_BANDS;
            ++i
        ) {

            if (
                !validPositive(f.band_percent[i]) ||
                f.band_percent[i] > 100.01f
            ) {

                compareSpectrum = false;

                break;
            }

            total += f.band_percent[i];
        }

        if (fabs(total - 100.0) > 1.0) {
            compareSpectrum = false;
        }
    }

    if (compareSpectrum) {

        for (
            uint8_t i = 0;
            i < NgProto::VIB_BANDS;
            ++i
        ) {

            dist += fabsf(
                f.band_percent[i] -
                b_.bands[i]
            );
        }

        dist *= 0.5f;
    }

    // ----------------------------------------------
    // CLASSIFICACAO: ANOMALIA
    // ----------------------------------------------

    if (
        zv >= Config::Z_ANOMALY ||
        zd >= Config::Z_ANOMALY ||
        (
            compareFrequency &&
            zh >= Config::Z_ANOMALY
        ) ||
        (
            compareSpectrum &&
            dist >= Config::SPECTRAL_ANOMALY_PCT
        )
    ) {

        return NgProto::VIB_ANOMALY;
    }

    // ----------------------------------------------
    // CLASSIFICACAO: ATENCAO
    // ----------------------------------------------

    if (
        zv >= Config::Z_ATTENTION ||
        zd >= Config::Z_ATTENTION ||
        (
            compareFrequency &&
            zh >= Config::Z_ATTENTION
        ) ||
        (
            compareSpectrum &&
            dist >= Config::SPECTRAL_ATTENTION_PCT
        )
    ) {

        return NgProto::VIB_ATTENTION;
    }

    // ----------------------------------------------
    // CLASSIFICACAO: NORMAL
    //
    // Normal em relacao aos criterios disponiveis.
    // ----------------------------------------------

    return NgProto::VIB_NORMAL;
}

