#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "Config.h"

class Bmp180 {
 public:
  bool begin();
  bool read(float& temperatureC, int32_t& pressurePa);
  bool available() const { return available_; }
 private:
  bool available_ = false;
  int16_t ac1_=0, ac2_=0, ac3_=0, b1_=0, b2_=0, mb_=0, mc_=0, md_=0;
  uint16_t ac4_=0, ac5_=0, ac6_=0;
  bool readU16_(uint8_t reg, uint16_t& v);
  bool readS16_(uint8_t reg, int16_t& v);
  bool write8_(uint8_t reg, uint8_t v);
  bool readRawTemp_(int32_t& ut);
  bool readRawPressure_(uint8_t oss, int32_t& up);
};
