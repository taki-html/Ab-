#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "Config.h"

class Barometer {
 public:
  enum class Type : uint8_t { NONE=0, BMP180=1, MS5611=2 };
  bool begin();
  bool read(float& temperatureC, int32_t& pressurePa);
  bool available() const { return type_ != Type::NONE; }
  Type type() const { return type_; }
  const char* typeName() const;
  uint8_t address() const { return addr_; }

 private:
  Type type_ = Type::NONE;
  uint8_t addr_ = 0;

  // BMP180/BMP085
  int16_t ac1_=0, ac2_=0, ac3_=0, b1_=0, b2_=0, mb_=0, mc_=0, md_=0;
  uint16_t ac4_=0, ac5_=0, ac6_=0;

  // MS5611 PROM C1..C6 (indice 1..6 usado)
  uint16_t c_[7]{};

  bool present_(uint8_t addr);
  bool writeCmd_(uint8_t cmd);
  bool writeReg8_(uint8_t reg, uint8_t v);
  bool readReg_(uint8_t reg, uint8_t* data, size_t n);
  bool readU16Reg_(uint8_t reg, uint16_t& v);
  bool readS16Reg_(uint8_t reg, int16_t& v);

  bool detectBmp180_();
  bool readBmp180_(float& temperatureC, int32_t& pressurePa);
  bool readBmpRawTemp_(int32_t& ut);
  bool readBmpRawPressure_(uint8_t oss, int32_t& up);

  bool detectMs5611_();
  bool readMsProm_(uint8_t index, uint16_t& value);
  bool readMsAdc_(uint8_t conversionCmd, uint32_t& value);
  bool readMs5611_(float& temperatureC, int32_t& pressurePa);
};
