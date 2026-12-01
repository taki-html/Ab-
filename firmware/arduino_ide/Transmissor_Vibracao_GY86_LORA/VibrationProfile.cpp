
#include "VibrationProfile.h"
#include <Preferences.h>
#include <cmath>
#include <cstring>

namespace {
    constexpr uint32_t MAGIC = 0x56494238u; // "VIB8"
}

void VibrationProfile::begin() {
    Preferences p;

    if (p.begin("vib_base8", true)) {
        if (p.getBytesLength("b") == sizeof(b_)) {
            p.getBytes("b", &b_, sizeof(b_));
            available_ = b_.magic == MAGIC;
        }
        p.end();
    }

    print();
}

void VibrationProfile::startLearning() {
    learning_ = true;
    n_ = 0;

    velSum_ = velSq_ = dispSum_ = dispSq_ = hzSum_ = hzSq_ = 0;

    memset(bandSum_, 0, sizeof(bandSum_));

    Serial.println(
        F("[BASE] Iniciado. Mantenha a maquina SAUDAVEL em regime normal.")
    );
}

void VibrationProfile::observe(const VibrationFrame& f) {
    if (!learning_ || !f.valid) return;

    ++n_;

    velSum_ += f.velocity_rms_mm_s;
    velSq_ += double(f.velocity_rms_mm_s) * f.velocity_rms_mm_s;

    dispSum_ += f.displacement_rms_um;
    dispSq_ += double(f.displacement_rms_um) * f.displacement_rms_um;

    hzSum_ += f.dominant_hz;
    hzSq_ += double(f.dominant_hz) * f.dominant_hz;

    for (uint8_t i = 0; i < NgProto::VIB_BANDS; ++i) {
        bandSum_[i] += f.band_percent[i];
    }
}

bool VibrationProfile::saveLearning() {
    if (!learning_ || n_ < Config::BASELINE_MIN_WINDOWS) {
        Serial.printf(
            "[BASE] insuficiente: %lu/%lu janelas\n",
            (unsigned long)n_,
            (unsigned long)Config::BASELINE_MIN_WINDOWS
        );

        return false;
    }

    b_.magic = MAGIC;

    b_.velMean = velSum_ / n_;
    b_.dispMean = dispSum_ / n_;
    b_.hzMean = hzSum_ / n_;

    double vv = velSq_ / n_ -
                double(b_.velMean) * b_.velMean;

    double dd = dispSq_ / n_ -
                double(b_.dispMean) * b_.dispMean;

    double hh = hzSq_ / n_ -
                double(b_.hzMean) * b_.hzMean;

    b_.velStd = float(sqrt(vv > 0 ? vv : 0));
    b_.dispStd = float(sqrt(dd > 0 ? dd : 0));
    b_.hzStd = float(sqrt(hh > 0 ? hh : 0));

    for (uint8_t i = 0; i < NgProto::VIB_BANDS; ++i) {
        b_.bands[i] = bandSum_[i] / n_;
    }

    Preferences p;

    if (!p.begin("vib_base8", false)) {
        return false;
    }

    size_t z = p.putBytes("b", &b_, sizeof(b_));

    p.end();

    available_ = z == sizeof(b_);
    learning_ = false;

    print();

    return available_;
}

void VibrationProfile::reset() {
    Preferences p;

    if (p.begin("vib_base8", false)) {
        p.clear();
        p.end();
    }

    available_ = false;
    learning_ = false;

    memset(&b_, 0, sizeof(b_));

    Serial.println(F("[BASE] apagado."));
}

void VibrationProfile::print() const {
    Serial.printf(
        "[BASE] salvo=%s | vel=%.2f +/- %.2f mm/s | "
        "desloc=%.2f +/- %.2f um | f=%.2f +/- %.2f Hz\n",

        available_ ? "SIM" : "NAO",
        b_.velMean,
        b_.velStd,
        b_.dispMean,
        b_.dispStd,
        b_.hzMean,
        b_.hzStd
    );

    if (Config::MANUFACTURER_REFERENCE_AVAILABLE) {
        Serial.printf(
            "[REF] RPM=%.0f | limite vel=%.2f mm/s | "
            "limite desloc=%.2f um\n",

            Config::MANUFACTURER_NOMINAL_RPM,
            Config::MANUFACTURER_MAX_VELOCITY_MM_S,
            Config::MANUFACTURER_MAX_DISPLACEMENT_UM
        );
    }
}

uint8_t VibrationProfile::evaluate(const VibrationFrame& f) const {
    if (Config::MANUFACTURER_REFERENCE_AVAILABLE) {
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

    if (!available_) {
        return NgProto::VIB_NO_BASELINE;
    }

    const float vs = fmaxf(
        b_.velStd,
        Config::VEL_STD_FLOOR
    );

    const float ds = fmaxf(
        b_.dispStd,
        Config::DISP_STD_FLOOR
    );

    const float hs = fmaxf(
        b_.hzStd,
        Config::HZ_STD_FLOOR
    );

    const float zv =
        fabsf(f.velocity_rms_mm_s - b_.velMean) / vs;

    const float zd =
        fabsf(f.displacement_rms_um - b_.dispMean) / ds;

    const float zh =
        fabsf(f.dominant_hz - b_.hzMean) / hs;

    float dist = 0;

    for (uint8_t i = 0; i < NgProto::VIB_BANDS; ++i) {
        dist += fabsf(f.band_percent[i] - b_.bands[i]);
    }

    dist *= 0.5f;

    if (
        zv >= Config::Z_ANOMALY ||
        zd >= Config::Z_ANOMALY ||
        zh >= Config::Z_ANOMALY ||
        dist >= Config::SPECTRAL_ANOMALY_PCT
    ) {
        return NgProto::VIB_ANOMALY;
    }

    if (
        zv >= Config::Z_ATTENTION ||
        zd >= Config::Z_ATTENTION ||
        zh >= Config::Z_ATTENTION ||
        dist >= Config::SPECTRAL_ATTENTION_PCT
    ) {
        return NgProto::VIB_ATTENTION;
    }

    return NgProto::VIB_NORMAL;
}
