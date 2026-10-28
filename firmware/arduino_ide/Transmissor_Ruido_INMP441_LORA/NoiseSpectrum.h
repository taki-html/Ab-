#pragma once
#include <Arduino.h>
#include "Config.h"
#include "LoraProtocol.h"

struct NoiseSpectrumFrame {
  bool valid = false;
  float a_weighted_rms_fs = 0.0f;
  float dominant_hz = 0.0f;
  float band_percent[NgProto::NOISE_BANDS]{};
};

class NoiseSpectrum {
 public:
  bool analyze(const int32_t* samples, size_t n, NoiseSpectrumFrame& out);
 private:
  float real_[Config::FFT_SIZE]{};
  float imag_[Config::FFT_SIZE]{};
  void fft_();
  static float aWeightDb_(float f);
  static uint8_t band_(float hz);
};
