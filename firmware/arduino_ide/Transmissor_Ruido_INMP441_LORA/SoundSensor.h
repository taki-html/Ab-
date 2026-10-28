#pragma once
#include <Arduino.h>
#include <ESP_I2S.h>
#include "Config.h"

class SoundSensor {
 public:
  bool begin();
  bool readWindow();
  const int32_t* samples() const { return samples_; }
  size_t sampleCount() const { return sample_count_; }
  float rawRmsFs() const { return raw_rms_fs_; }
 private:
  I2SClass i2s_;
  int32_t samples_[Config::FFT_SIZE]{};
  size_t sample_count_ = 0;
  float raw_rms_fs_ = 0.0f;
};
