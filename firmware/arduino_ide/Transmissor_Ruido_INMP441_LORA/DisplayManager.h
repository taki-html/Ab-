#pragma once
#include <Arduino.h>
#include "Config.h"
#include "NoiseSafety.h"
#include "NoiseSpectrum.h"
#if NOISE_LCD_ENABLE
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#endif

class DisplayManager {
 public:
  void begin();
  void update(const NoiseSafetyState& s,const NoiseSpectrumFrame& f);
 private:
  uint32_t last_=0;
#if NOISE_LCD_ENABLE
  LiquidCrystal_I2C lcd_{Config::LCD_ADDR,16,2};
#endif
};
