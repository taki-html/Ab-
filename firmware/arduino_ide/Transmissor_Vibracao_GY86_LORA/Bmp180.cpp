#include "Bmp180.h"

bool Bmp180::readU16_(uint8_t reg, uint16_t& v) {
  Wire.beginTransmission(Config::BMP_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)Config::BMP_ADDR, 2, true) != 2) return false;
  v = (uint16_t(Wire.read()) << 8) | uint16_t(Wire.read());
  return true;
}

bool Bmp180::readS16_(uint8_t reg, int16_t& v) {
  uint16_t u = 0;
  if (!readU16_(reg, u)) return false;
  v = int16_t(u);
  return true;
}

bool Bmp180::write8_(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(Config::BMP_ADDR);
  Wire.write(reg);
  Wire.write(v);
  return Wire.endTransmission() == 0;
}

bool Bmp180::begin() {
  Wire.beginTransmission(Config::BMP_ADDR);
  if (Wire.endTransmission() != 0) {
    available_ = false;
    Serial.println(F("[BMP180] nao encontrado em 0x77; vibracao continua sem ambiente."));
    return false;
  }

  bool ok = true;
  ok &= readS16_(0xAA, ac1_);
  ok &= readS16_(0xAC, ac2_);
  ok &= readS16_(0xAE, ac3_);
  ok &= readU16_(0xB0, ac4_);
  ok &= readU16_(0xB2, ac5_);
  ok &= readU16_(0xB4, ac6_);
  ok &= readS16_(0xB6, b1_);
  ok &= readS16_(0xB8, b2_);
  ok &= readS16_(0xBA, mb_);
  ok &= readS16_(0xBC, mc_);
  ok &= readS16_(0xBE, md_);

  // Valores 0/0xFFFF normalmente indicam barramento ou sensor invalido.
  if (!ok || ac4_ == 0 || ac5_ == 0 || ac6_ == 0 || ac4_ == 0xFFFF) {
    available_ = false;
    Serial.println(F("[BMP180] calibracao interna invalida."));
    return false;
  }
  available_ = true;
  Serial.println(F("[BMP180] OK em 0x77."));
  return true;
}

bool Bmp180::readRawTemp_(int32_t& ut) {
  if (!write8_(0xF4, 0x2E)) return false;
  delay(5);
  uint16_t u = 0;
  if (!readU16_(0xF6, u)) return false;
  ut = u;
  return true;
}

bool Bmp180::readRawPressure_(uint8_t oss, int32_t& up) {
  if (oss > 3) oss = 3;
  if (!write8_(0xF4, uint8_t(0x34 + (oss << 6)))) return false;
  static const uint8_t waitMs[4] = {5, 8, 14, 26};
  delay(waitMs[oss]);
  Wire.beginTransmission(Config::BMP_ADDR);
  Wire.write(0xF6);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)Config::BMP_ADDR, 3, true) != 3) return false;
  const int32_t raw = (int32_t(Wire.read()) << 16) | (int32_t(Wire.read()) << 8) | Wire.read();
  up = raw >> (8 - oss);
  return true;
}

bool Bmp180::read(float& temperatureC, int32_t& pressurePa) {
  if (!available_) return false;
  constexpr uint8_t OSS = 1; // compromisso entre tempo e ruido
  int32_t ut = 0, up = 0;
  if (!readRawTemp_(ut) || !readRawPressure_(OSS, up)) return false;

  int32_t x1 = ((ut - int32_t(ac6_)) * int32_t(ac5_)) >> 15;
  const int32_t denom = x1 + int32_t(md_);
  if (denom == 0) return false;
  int32_t x2 = int32_t((int64_t(mc_) * 2048LL) / denom);
  int32_t b5 = x1 + x2;
  temperatureC = float((b5 + 8) >> 4) / 10.0f;

  int32_t b6 = b5 - 4000;
  x1 = int32_t((int64_t(b2_) * ((int64_t(b6) * b6) >> 12)) >> 11);
  x2 = (int32_t(ac2_) * b6) >> 11;
  int32_t x3 = x1 + x2;
  int32_t b3 = int32_t((((int64_t(ac1_) * 4 + x3) * (1LL << OSS)) + 2) >> 2);
  x1 = (int32_t(ac3_) * b6) >> 13;
  x2 = int32_t((int64_t(b1_) * ((int64_t(b6) * b6) >> 12)) >> 16);
  x3 = ((x1 + x2) + 2) >> 2;
  uint32_t b4 = (uint32_t(ac4_) * uint32_t(x3 + 32768)) >> 15;
  if (b4 == 0) return false;
  const int64_t b7s = int64_t(up - b3) * int64_t(50000UL >> OSS);
  if (b7s <= 0) return false;
  const uint64_t b7 = uint64_t(b7s);
  int32_t p = (b7 < 0x80000000ULL) ? int32_t((b7 * 2ULL) / b4) : int32_t((b7 / b4) * 2ULL);
  x1 = (p >> 8) * (p >> 8);
  x1 = (x1 * 3038) >> 16;
  x2 = (-7357 * p) >> 16;
  p = p + ((x1 + x2 + 3791) >> 4);
  pressurePa = p;

  return isfinite(temperatureC) && temperatureC > -50.0f && temperatureC < 100.0f && pressurePa > 30000 && pressurePa < 120000;
}
