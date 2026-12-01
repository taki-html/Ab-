
#include "VibrationAnalyzer.h"
#include <cmath>
#include <cstring>

// ======================================================
// THE HIVE - V8.2.0
// PROCESSAMENTO DIGITAL DE SINAIS DE VIBRACAO
// ======================================================

namespace {

constexpr double PI_D =
    3.14159265358979323846;

constexpr float PI_F =
    3.14159265358979323846f;

// ======================================================
// GANHO DE POTENCIA EXATO DA JANELA HANN SIMETRICA
//
// U = (1/N) * soma(w[n]^2)
//
// Para Hann simetrica, N > 3:
// U = 3*(N-1)/(8*N)
// ======================================================

constexpr double HANN_POWER_GAIN =
    3.0 * double(Config::FFT_SIZE - 1) /
    (8.0 * double(Config::FFT_SIZE));

constexpr double G_SQUARED =
    double(Config::G_M_S2) *
    double(Config::G_M_S2);

// Limite numerico
constexpr double EPSILON = 1e-20;

// ======================================================
// BANDAS ESPECTRAIS EM Hz
// ======================================================

static_assert(
    NgProto::VIB_BANDS == 6,
    "Quantidade de bandas espectrais inconsistente"
);

constexpr float BL[NgProto::VIB_BANDS] = {
    5.0f,
    10.0f,
    25.0f,
    50.0f,
    100.0f,
    150.0f
};

constexpr float BH[NgProto::VIB_BANDS] = {
    10.0f,
    25.0f,
    50.0f,
    100.0f,
    150.0f,
    180.0f
};

}

// ======================================================
// IDENTIFICACAO DA BANDA ESPECTRAL
// ======================================================

uint8_t VibrationAnalyzer::band_(float h) {

    for (
        uint8_t i = 0;
        i < NgProto::VIB_BANDS;
        ++i
    ) {

        const bool lastBand =
            i == NgProto::VIB_BANDS - 1;

        if (
            h >= BL[i] &&
            (
                h < BH[i] ||
                (lastBand && h <= BH[i])
            )
        ) {
            return i;
        }
    }

    return 255;
}

// ======================================================
// FFT RADIX-2
// TRANSFORMADA RAPIDA DE FOURIER
// ======================================================

void VibrationAnalyzer::fft_() {

    const size_t n = Config::FFT_SIZE;

    // --------------------------------------------------
    // REORDENACAO BIT-REVERSAL
    // --------------------------------------------------

    for (
        size_t i = 1, j = 0;
        i < n;
        ++i
    ) {

        size_t bit = n >> 1;

        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }

        j ^= bit;

        if (i < j) {

            float t = real_[i];

            real_[i] = real_[j];
            real_[j] = t;

            t = imag_[i];

            imag_[i] = imag_[j];
            imag_[j] = t;
        }
    }

    // --------------------------------------------------
    // ESTAGIOS DA FFT
    // --------------------------------------------------

    for (
        size_t len = 2;
        len <= n;
        len <<= 1
    ) {

        const double angle =
            -2.0 * PI_D / double(len);

        const double wlr = cos(angle);
        const double wli = sin(angle);

        const size_t h = len >> 1;

        for (
            size_t i = 0;
            i < n;
            i += len
        ) {

            // Usar double na recorrencia reduz
            // acumulacao de erro numerico.

            double wr = 1.0;
            double wi = 0.0;

            for (
                size_t j = 0;
                j < h;
                ++j
            ) {

                const size_t u = i + j;
                const size_t v = u + h;

                const float vr = float(
                    real_[v] * wr -
                    imag_[v] * wi
                );

                const float vi = float(
                    real_[v] * wi +
                    imag_[v] * wr
                );

                const float ur = real_[u];
                const float ui = imag_[u];

                real_[u] = ur + vr;
                imag_[u] = ui + vi;

                real_[v] = ur - vr;
                imag_[v] = ui - vi;

                const double nwr =
                    wr * wlr - wi * wli;

                wi = wr * wli + wi * wlr;

                wr = nwr;
            }
        }
    }
}

// ======================================================
// ESPECTRO DE UM EIXO
// ======================================================

VibrationAnalyzer::AxisSpectrum
VibrationAnalyzer::spectrumAxis_(
    const float* src,
    float mean
) {

    AxisSpectrum s{};

    memset(
        power_,
        0,
        sizeof(power_)
    );

    const size_t n = Config::FFT_SIZE;

    // --------------------------------------------------
    // REMOCAO DC E APLICACAO DA JANELA HANN
    //
    // w[n] = 0.5 * (1 - cos(2*pi*n/(N-1)))
    // --------------------------------------------------

    for (
        size_t i = 0;
        i < n;
        ++i
    ) {

        const float w =
            0.5f * (
                1.0f -
                cosf(
                    2.0f * PI_F *
                    float(i) /
                    float(n - 1)
                )
            );

        real_[i] =
            (src[i] - mean) * w;

        imag_[i] = 0.0f;
    }

    // Executa FFT
    fft_();

    // --------------------------------------------------
    // NORMALIZACAO ESPECTRAL
    //
    // P[k] = 2*|X[k]|^2 / (N^2 * U)
    // --------------------------------------------------

    const double norm =
        1.0 /
        (
            double(n) *
            double(n) *
            HANN_POWER_GAIN
        );

    // --------------------------------------------------
    // PROCESSAMENTO DO ESPECTRO UNILATERAL
    //
    // DC e Nyquist excluidos da faixa de analise.
    // --------------------------------------------------

    for (
        size_t k = 1;
        k < n / 2;
        ++k
    ) {

        const float hz =
            float(k) *
            Config::FFT_RESOLUTION_HZ;

        if (
            hz < Config::ANALYSIS_MIN_HZ ||
            hz > Config::ANALYSIS_MAX_HZ
        ) {
            continue;
        }

        const double rawP =
            double(real_[k]) * real_[k] +
            double(imag_[k]) * imag_[k];

        // Potencia da aceleracao em g^2
        const double accelPowerG2 =
            2.0 * rawP * norm;

        // Conversao para (m/s^2)^2
        const double accelPowerSI =
            accelPowerG2 * G_SQUARED;

        if (
            !std::isfinite(accelPowerSI) ||
            accelPowerSI < 0.0
        ) {
            continue;
        }

        power_[k] =
            float(accelPowerSI);

        s.accelPower += accelPowerSI;

        // ----------------------------------------------
        // POTENCIA POR BANDA
        // ----------------------------------------------

        const uint8_t b = band_(hz);

        if (b < NgProto::VIB_BANDS) {

            s.bandPower[b] +=
                accelPowerSI;
        }

        // ----------------------------------------------
        // MAIOR COMPONENTE DO EIXO
        // ----------------------------------------------

        if (
            accelPowerSI >
            s.maxPower
        ) {

            s.maxPower =
                float(accelPowerSI);

            s.maxBin = k;
        }

        // Espectro combinado dos tres eixos
        combinedPower_[k] +=
            float(accelPowerSI);

        // ----------------------------------------------
        // FREQUENCIA ANGULAR
        //
        // omega = 2*pi*f
        // ----------------------------------------------

        const double omega =
            2.0 * PI_D * double(hz);

        const double omega2 =
            omega * omega;

        // ----------------------------------------------
        // INTEGRACAO ESPECTRAL DA VELOCIDADE
        //
        // Pv(f) = Pa(f) / omega^2
        // ----------------------------------------------

        if (
            hz >= Config::VELOCITY_MIN_HZ
        ) {

            s.velocityPower +=
                accelPowerSI / omega2;
        }

        // ----------------------------------------------
        // INTEGRACAO ESPECTRAL DO DESLOCAMENTO
        //
        // Pd(f) = Pa(f) / omega^4
        // ----------------------------------------------

        if (
            hz >= Config::DISPLACEMENT_MIN_HZ
        ) {

            s.displacementPower +=
                accelPowerSI /
                (omega2 * omega2);
        }
    }

    return s;
}

// ======================================================
// INTERPOLACAO LOG-PARABOLICA DO PICO
// ======================================================

float VibrationAnalyzer::interpolatePeak_(
    size_t k
) const {

    const float centerHz =
        float(k) *
        Config::FFT_RESOLUTION_HZ;

    if (
        k < 2 ||
        k + 1 >= Config::FFT_SIZE / 2
    ) {
        return centerHz;
    }

    const float leftHz =
        float(k - 1) *
        Config::FFT_RESOLUTION_HZ;

    const float rightHz =
        float(k + 1) *
        Config::FFT_RESOLUTION_HZ;

    // Evita interpolar utilizando bins
    // excluidos da faixa de analise.

    if (
        leftHz < Config::ANALYSIS_MIN_HZ ||
        rightHz > Config::ANALYSIS_MAX_HZ
    ) {
        return centerHz;
    }

    const double left =
        combinedPower_[k - 1];

    const double center =
        combinedPower_[k];

    const double right =
        combinedPower_[k + 1];

    if (
        left <= EPSILON ||
        center <= EPSILON ||
        right <= EPSILON
    ) {
        return centerHz;
    }

    // Interpolacao no logaritmo da potencia
    // Adequada para estimar picos de sinais
    // aproximadamente senoidais com janela Hann.

    const double yl = log(left);
    const double yc = log(center);
    const double yr = log(right);

    const double denominator =
        yl - 2.0 * yc + yr;

    double delta = 0.0;

    if (denominator < -EPSILON) {

        delta =
            0.5 * (yl - yr) /
            denominator;

        delta =
            fmax(-0.5, fmin(0.5, delta));
    }

    const float estimatedHz =
        float(
            (double(k) + delta) *
            Config::FFT_RESOLUTION_HZ
        );

    if (
        !std::isfinite(estimatedHz) ||
        estimatedHz < Config::ANALYSIS_MIN_HZ ||
        estimatedHz > Config::ANALYSIS_MAX_HZ
    ) {
        return centerHz;
    }

    return estimatedHz;
}

// ======================================================
// IDENTIFICACAO DOS TRES PRINCIPAIS PICOS
// ======================================================

void VibrationAnalyzer::findTopPeaks_(
    float& p1,
    float& p2,
    float& p3
) const {

    p1 = p2 = p3 = 0.0f;

    bool excluded[
        Config::FFT_SIZE / 2
    ]{};

    float* out[3] = {
        &p1,
        &p2,
        &p3
    };

    float firstPower = 0.0f;

    const int guard =
        int(
            ceilf(
                Config::PEAK_MIN_SEPARATION_HZ /
                Config::FFT_RESOLUTION_HZ
            )
        );

    for (
        uint8_t rank = 0;
        rank < 3;
        ++rank
    ) {

        float best = 0.0f;

        size_t bestBin = 0;

        for (
            size_t k = 1;
            k + 1 < Config::FFT_SIZE / 2;
            ++k
        ) {

            const float hz =
                float(k) *
                Config::FFT_RESOLUTION_HZ;

            if (
                hz < Config::ANALYSIS_MIN_HZ ||
                hz > Config::ANALYSIS_MAX_HZ ||
                excluded[k]
            ) {
                continue;
            }

            const float center =
                combinedPower_[k];

            const float left =
                combinedPower_[k - 1];

            const float right =
                combinedPower_[k + 1];

            // Somente maximos locais
            const bool localPeak =
                center > left &&
                center >= right;

            if (!localPeak) {
                continue;
            }

            if (center > best) {

                best = center;
                bestBin = k;
            }
        }

        if (
            bestBin == 0 ||
            best <= EPSILON
        ) {
            break;
        }

        if (rank == 0) {

            firstPower = best;

        } else if (
            firstPower > 0.0f &&
            best <
            firstPower *
            Config::PEAK_RELATIVE_MIN
        ) {
            break;
        }

        // Frequencia refinada
        *out[rank] =
            interpolatePeak_(bestBin);

        // Exclui a regiao vizinha
        // para evitar contar o mesmo pico
        // varias vezes.

        for (
            int d = -guard;
            d <= guard;
            ++d
        ) {

            const int idx =
                int(bestBin) + d;

            if (
                idx > 0 &&
                idx < int(
                    Config::FFT_SIZE / 2
                )
            ) {
                excluded[idx] = true;
            }
        }
    }
}

// ======================================================
// INDICADORES DE QUALIDADE ESPECTRAL
// ======================================================

void VibrationAnalyzer::spectralQuality_(
    VibrationFrame& out
) const {

    double totalPower = 0.0;
    double noisePower = 0.0;
    double peakPower = 0.0;

    size_t noiseBins = 0;
    size_t peakBins = 0;
    size_t dominantBin = 0;

    float maxPower = 0.0f;

    // Localiza maior componente espectral
    for (
        size_t k = 1;
        k < Config::FFT_SIZE / 2;
        ++k
    ) {

        const float hz =
            float(k) *
            Config::FFT_RESOLUTION_HZ;

        if (
            hz < Config::ANALYSIS_MIN_HZ ||
            hz > Config::ANALYSIS_MAX_HZ
        ) {
            continue;
        }

        const float p =
            combinedPower_[k];

        totalPower += p;

        if (p > maxPower) {

            maxPower = p;
            dominantBin = k;
        }
    }

    if (
        totalPower <= EPSILON ||
        dominantBin == 0
    ) {

        out.spectral_confidence_pct = 0.0f;
        out.peak_snr_db = 0.0f;
        out.frequency_valid = false;

        return;
    }

    // A janela Hann distribui a energia
    // do pico entre bins vizinhos.
    //
    // Considerar +/- 2 bins para estimar
    // a energia da componente dominante.

    constexpr int peakGuard = 2;

    for (
        size_t k = 1;
        k < Config::FFT_SIZE / 2;
        ++k
    ) {

        const float hz =
            float(k) *
            Config::FFT_RESOLUTION_HZ;

        if (
            hz < Config::ANALYSIS_MIN_HZ ||
            hz > Config::ANALYSIS_MAX_HZ
        ) {
            continue;
        }

        const int distance =
            int(k) - int(dominantBin);

        if (
            distance >= -peakGuard &&
            distance <= peakGuard
        ) {

            peakPower +=
                combinedPower_[k];

            ++peakBins;

        } else {

            noisePower +=
                combinedPower_[k];

            ++noiseBins;
        }
    }

    // Concentracao da energia espectral
    // na regiao da frequencia dominante.

    out.spectral_confidence_pct =
        float(
            100.0 *
            peakPower /
            totalPower
        );

    out.spectral_confidence_pct =
        fmaxf(
            0.0f,
            fminf(
                100.0f,
                out.spectral_confidence_pct
            )
        );

    const double noiseMean =
        noiseBins > 0
        ? noisePower / double(noiseBins)
        : 0.0;

    const double peakMean =
        peakBins > 0
        ? peakPower / double(peakBins)
        : 0.0;

    // Estimativa da relacao entre potencia
    // media do pico e fundo espectral.
    //
    // Nao equivale a uma SNR metrologica
    // obtida por instrumento calibrado.

    if (peakMean > EPSILON) {

        out.peak_snr_db =
            float(
                10.0 *
                log10(
                    peakMean /
                    fmax(noiseMean, EPSILON)
                )
            );

    } else {

        out.peak_snr_db = 0.0f;
    }

    // Criterio preliminar de validade.
    // Os limites serao ajustados
    // experimentalmente.

    out.frequency_valid =
        std::isfinite(out.peak_snr_db) &&
        out.dominant_hz > 0.0f &&
        out.peak_snr_db >= 10.0f &&
        out.spectral_confidence_pct >= 20.0f &&
        out.rms_vector_g >= 0.015f;
}

// ======================================================
// ANALISE COMPLETA DOS TRES EIXOS
// ======================================================

bool VibrationAnalyzer::analyze(
    const float* x,
    const float* y,
    const float* z,
    size_t n,
    VibrationFrame& out
) {

    out = VibrationFrame{};

    if (
        !x ||
        !y ||
        !z ||
        n != Config::FFT_SIZE
    ) {
        return false;
    }

    memset(
        combinedPower_,
        0,
        sizeof(combinedPower_)
    );

    const float* a[3] = {
        x,
        y,
        z
    };

    float mean[3]{};

    // ==================================================
    // VALIDACAO E CALCULO DAS MEDIAS
    // ==================================================

    for (
        uint8_t axis = 0;
        axis < 3;
        ++axis
    ) {

        double sum = 0.0;

        for (
            size_t i = 0;
            i < n;
            ++i
        ) {

            if (
                !std::isfinite(
                    a[axis][i]
                )
            ) {
                return false;
            }

            sum += a[axis][i];
        }

        mean[axis] =
            float(sum / double(n));
    }

    // ==================================================
    // RMS INDIVIDUAL DE CADA EIXO
    //
    // RMS = sqrt(sum((a[n]-media)^2)/N)
    // ==================================================

    double vec2 = 0.0;

    for (
        uint8_t axis = 0;
        axis < 3;
        ++axis
    ) {

        double sum2 = 0.0;

        for (
            size_t i = 0;
            i < n;
            ++i
        ) {

            const double d =
                double(a[axis][i]) -
                double(mean[axis]);

            sum2 += d * d;
        }

        const double axisPower =
            sum2 / double(n);

        out.rms_g[axis] =
            float(sqrt(axisPower));

        vec2 += axisPower;
    }

    // ==================================================
    // RMS VETORIAL
    //
    // RMSv = sqrt(RMSx^2 + RMSy^2 + RMSz^2)
    // ==================================================

    out.rms_vector_g =
        float(sqrt(vec2));

    // ==================================================
    // PICO VETORIAL
    // ==================================================

    double peakSquared = 0.0;

    for (
        size_t i = 0;
        i < n;
        ++i
    ) {

        const double dx =
            double(x[i]) - mean[0];

        const double dy =
            double(y[i]) - mean[1];

        const double dz =
            double(z[i]) - mean[2];

        const double m2 =
            dx * dx +
            dy * dy +
            dz * dz;

        if (m2 > peakSquared) {

            peakSquared = m2;
        }
    }

    out.peak_g =
        float(sqrt(peakSquared));

    // ==================================================
    // FATOR DE CRISTA
    //
    // CF = Pico / RMS
    // ==================================================

    out.crest_factor =
        out.rms_vector_g > 1e-9f

        ? out.peak_g /
          out.rms_vector_g

        : 0.0f;

    // ==================================================
    // ANALISE ESPECTRAL DOS TRES EIXOS
    // ==================================================

    AxisSpectrum sp[3]{};

    double totalAccel = 0.0;
    double totalVel = 0.0;
    double totalDisp = 0.0;

    double totalBands[
        NgProto::VIB_BANDS
    ]{};

    for (
        uint8_t axis = 0;
        axis < 3;
        ++axis
    ) {

        sp[axis] =
            spectrumAxis_(
                a[axis],
                mean[axis]
            );

        totalAccel +=
            sp[axis].accelPower;

        totalVel +=
            sp[axis].velocityPower;

        totalDisp +=
            sp[axis].displacementPower;

        for (
            uint8_t b = 0;
            b < NgProto::VIB_BANDS;
            ++b
        ) {

            totalBands[b] +=
                sp[axis].bandPower[b];
        }
    }

    // ==================================================
    // IDENTIFICACAO DOS PICOS
    // ==================================================

    findTopPeaks_(
        out.dominant_hz,
        out.peak2_hz,
        out.peak3_hz
    );

    // ==================================================
    // VELOCIDADE RMS
    //
    // v_RMS = sqrt(sum(Pv))
    //
    // m/s -> mm/s
    // ==================================================

    out.velocity_rms_mm_s =
        totalVel > 0.0

        ? float(
            sqrt(totalVel) *
            1000.0
          )

        : 0.0f;

    // ==================================================
    // DESLOCAMENTO RMS
    //
    // d_RMS = sqrt(sum(Pd))
    //
    // m -> micrometros
    // ==================================================

    out.displacement_rms_um =
        totalDisp > 0.0

        ? float(
            sqrt(totalDisp) *
            1000000.0
          )

        : 0.0f;

    // ==================================================
    // ACELERACAO RMS NA BANDA ESPECTRAL
    // ==================================================

    out.spectral_rms_g =
        totalAccel > 0.0

        ? float(
            sqrt(totalAccel) /
            Config::G_M_S2
          )

        : 0.0f;

    // ==================================================
    // DISTRIBUICAO PERCENTUAL DAS BANDAS
    // ==================================================

    if (totalAccel > EPSILON) {

        for (
            uint8_t b = 0;
            b < NgProto::VIB_BANDS;
            ++b
        ) {

            out.band_percent[b] =
                float(
                    100.0 *
                    totalBands[b] /
                    totalAccel
                );
        }
    }

    // ==================================================
    // IDENTIFICACAO DO EIXO DOMINANTE
    //
    // Compara a contribuicao dos eixos
    // na regiao da frequencia dominante.
    // ==================================================

    out.dominant_axis = 0;

    if (out.dominant_hz > 0.0f) {

        const int center =
            int(
                lroundf(
                    out.dominant_hz /
                    Config::FFT_RESOLUTION_HZ
                )
            );

        double strongest = 0.0;

        for (
            uint8_t axis = 0;
            axis < 3;
            ++axis
        ) {

            // Recalcula apenas para recuperar
            // o espectro individual do eixo.

            // Preserva o espectro combinado:
            // o metodo spectrumAxis_ adiciona
            // novamente as potencias.

            for (
                size_t k = 0;
                k < Config::FFT_SIZE / 2;
                ++k
            ) {
                combinedBackup_[k] =
                    combinedPower_[k];
            }

            spectrumAxis_(
                a[axis],
                mean[axis]
            );

            double axisPower = 0.0;

            for (
                int d = -2;
                d <= 2;
                ++d
            ) {

                const int k =
                    center + d;

                if (
                    k > 0 &&
                    k < int(
                        Config::FFT_SIZE / 2
                    )
                ) {
                    axisPower += power_[k];
                }
            }

            memcpy(
                combinedPower_,
                combinedBackup_,
                sizeof(combinedPower_)
            );

            if (axisPower > strongest) {

                strongest = axisPower;

                out.dominant_axis = axis;
            }
        }
    }

    // ==================================================
    // QUALIDADE ESPECTRAL
    // ==================================================

    spectralQuality_(out);

    // ==================================================
    // VALIDACAO FINAL
    //
    // Uma medicao em repouso pode ser valida
    // mesmo sem frequencia dominante confiavel.
    // ==================================================

    out.valid =
        std::isfinite(out.rms_vector_g) &&
        std::isfinite(out.peak_g) &&
        std::isfinite(out.crest_factor) &&
        std::isfinite(out.velocity_rms_mm_s) &&
        std::isfinite(out.displacement_rms_um) &&
        std::isfinite(out.spectral_rms_g);

    return out.valid;
}
