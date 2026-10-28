#pragma once
#include <Arduino.h>
#include "Config.h"
#include "LoraProtocol.h"

struct VibrationFrame {
  bool valid=false;
  float rms_g[3]{};
  float rms_vector_g=0;
  float peak_g=0;
  float velocity_rms_mm_s=0;
  float displacement_rms_um=0;
  float dominant_hz=0;
  float peak2_hz=0;
  float peak3_hz=0;
  float crest_factor=0;
  uint8_t dominant_axis=0;
  float band_percent[NgProto::VIB_BANDS]{};
};

class VibrationAnalyzer {
 public:
  bool analyze(const float* x,const float* y,const float* z,size_t n,VibrationFrame& out);
 private:
  struct AxisSpectrum {
    double accelPower=0;
    double velocityPower=0;
    double displacementPower=0;
    double bandPower[NgProto::VIB_BANDS]{};
    float maxPower=0;
    size_t maxBin=0;
  };
  float real_[Config::FFT_SIZE]{};
  float imag_[Config::FFT_SIZE]{};
  float power_[Config::FFT_SIZE/2]{};
  float combinedPower_[Config::FFT_SIZE/2]{};
  void fft_();
  AxisSpectrum spectrumAxis_(const float* src,float mean,float rms);
  void findTopPeaks_(float& p1,float& p2,float& p3) const;
  static uint8_t band_(float hz);
};
