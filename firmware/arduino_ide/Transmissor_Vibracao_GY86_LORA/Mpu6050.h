#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "Config.h"

struct AccelSample { float x; float y; float z; };

class Mpu6050 {
 public:
  bool begin();
  bool read(AccelSample& s);
  uint8_t whoAmI() const { return who_; }
 private:
  uint8_t who_=0;
  bool writeReg_(uint8_t reg,uint8_t value);
  bool readBytes_(uint8_t reg,uint8_t* dst,size_t n);
};
