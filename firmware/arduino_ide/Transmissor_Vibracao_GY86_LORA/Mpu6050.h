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
  uint8_t address() const { return addr_; }
 private:
  uint8_t who_=0;
  uint8_t addr_=Config::MPU_ADDR;
  bool writeReg_(uint8_t reg,uint8_t value);
  bool readBytes_(uint8_t reg,uint8_t* dst,size_t n);
  bool present_(uint8_t addr);
};
