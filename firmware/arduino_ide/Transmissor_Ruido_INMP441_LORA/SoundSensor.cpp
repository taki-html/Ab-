#include "SoundSensor.h"
#include <cmath>

bool SoundSensor::begin() {
  i2s_.setPins(Config::I2S_SCK_PIN, Config::I2S_WS_PIN, -1, Config::I2S_SD_PIN);
  const bool ok = i2s_.begin(I2S_MODE_STD, Config::SAMPLE_RATE,
                             I2S_DATA_BIT_WIDTH_32BIT,
                             I2S_SLOT_MODE_MONO,
                             I2S_STD_SLOT_LEFT);
  Serial.printf("[I2S] INMP441 %s | Fs=%lu Hz | N=%u\n",
                ok ? "OK" : "FALHA",
                (unsigned long)Config::SAMPLE_RATE,
                (unsigned)Config::FFT_SIZE);
  return ok;
}

bool SoundSensor::readWindow() {
  const size_t wanted = sizeof(samples_);
  const size_t bytes = i2s_.readBytes(reinterpret_cast<char*>(samples_), wanted);
  sample_count_ = bytes / sizeof(int32_t);
  if (sample_count_ != Config::FFT_SIZE) return false;

  double mean = 0.0;
  for (size_t i = 0; i < sample_count_; ++i) mean += double(samples_[i] >> 8);
  mean /= double(sample_count_);

  double sum2 = 0.0;
  for (size_t i = 0; i < sample_count_; ++i) {
    const double x = double(samples_[i] >> 8) - mean;
    sum2 += x * x;
  }
  constexpr double fullScale24 = 8388608.0;
  raw_rms_fs_ = float(std::sqrt(sum2 / double(sample_count_)) / fullScale24);
  return std::isfinite(raw_rms_fs_) && raw_rms_fs_ > 0.0f;
}
