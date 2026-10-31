#include "Barometer.h"
#include <cmath>
#include <cstring>

bool Barometer::present_(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

bool Barometer::writeCmd_(uint8_t cmd) {
  Wire.beginTransmission(addr_);
  Wire.write(cmd);
  return Wire.endTransmission() == 0;
}

bool Barometer::writeReg8_(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(addr_);
  Wire.write(reg);
  Wire.write(v);
  return Wire.endTransmission() == 0;
}

bool Barometer::readReg_(uint8_t reg, uint8_t* data, size_t n) {
  Wire.beginTransmission(addr_);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)addr_, (int)n, true) != n) return false;
  for (size_t i=0; i<n; ++i) data[i] = (uint8_t)Wire.read();
  return true;
}

bool Barometer::readU16Reg_(uint8_t reg, uint16_t& v) {
  uint8_t b[2]{};
  if (!readReg_(reg,b,2)) return false;
  v = (uint16_t(b[0])<<8) | b[1];
  return true;
}

bool Barometer::readS16Reg_(uint8_t reg, int16_t& v) {
  uint16_t u=0;
  if (!readU16Reg_(reg,u)) return false;
  v = (int16_t)u;
  return true;
}

bool Barometer::detectBmp180_() {
  uint8_t id=0;
  if (!readReg_(0xD0,&id,1) || id != 0x55) return false;
  bool ok=true;
  ok &= readS16Reg_(0xAA,ac1_); ok &= readS16Reg_(0xAC,ac2_); ok &= readS16Reg_(0xAE,ac3_);
  ok &= readU16Reg_(0xB0,ac4_); ok &= readU16Reg_(0xB2,ac5_); ok &= readU16Reg_(0xB4,ac6_);
  ok &= readS16Reg_(0xB6,b1_); ok &= readS16Reg_(0xB8,b2_); ok &= readS16Reg_(0xBA,mb_);
  ok &= readS16Reg_(0xBC,mc_); ok &= readS16Reg_(0xBE,md_);
  if (!ok || ac4_==0 || ac5_==0 || ac6_==0 || ac4_==0xFFFF) return false;
  type_=Type::BMP180;
  return true;
}

bool Barometer::readBmpRawTemp_(int32_t& ut) {
  if (!writeReg8_(0xF4,0x2E)) return false;
  delay(5);
  uint16_t u=0; if(!readU16Reg_(0xF6,u)) return false; ut=u; return true;
}

bool Barometer::readBmpRawPressure_(uint8_t oss, int32_t& up) {
  if (oss>3) oss=3;
  if (!writeReg8_(0xF4,uint8_t(0x34+(oss<<6)))) return false;
  static const uint8_t waitMs[4]={5,8,14,26}; delay(waitMs[oss]);
  uint8_t b[3]{}; if(!readReg_(0xF6,b,3)) return false;
  const int32_t raw=(int32_t(b[0])<<16)|(int32_t(b[1])<<8)|b[2];
  up=raw>>(8-oss); return true;
}

bool Barometer::readBmp180_(float& temperatureC, int32_t& pressurePa) {
  constexpr uint8_t OSS=1;
  int32_t ut=0,up=0; if(!readBmpRawTemp_(ut)||!readBmpRawPressure_(OSS,up)) return false;
  int32_t x1=((ut-int32_t(ac6_))*int32_t(ac5_))>>15;
  const int32_t denom=x1+int32_t(md_); if(denom==0) return false;
  int32_t x2=int32_t((int64_t(mc_)*2048LL)/denom);
  int32_t b5=x1+x2; temperatureC=float((b5+8)>>4)/10.0f;
  int32_t b6=b5-4000;
  x1=int32_t((int64_t(b2_)*((int64_t(b6)*b6)>>12))>>11);
  x2=(int32_t(ac2_)*b6)>>11;
  int32_t x3=x1+x2;
  int32_t b3=int32_t((((int64_t(ac1_)*4+x3)*(1LL<<OSS))+2)>>2);
  x1=(int32_t(ac3_)*b6)>>13;
  x2=int32_t((int64_t(b1_)*((int64_t(b6)*b6)>>12))>>16);
  x3=((x1+x2)+2)>>2;
  uint32_t b4=(uint32_t(ac4_)*uint32_t(x3+32768))>>15; if(!b4)return false;
  const int64_t b7s=int64_t(up-b3)*int64_t(50000UL>>OSS); if(b7s<=0)return false;
  const uint64_t b7=uint64_t(b7s);
  int32_t p=(b7<0x80000000ULL)?int32_t((b7*2ULL)/b4):int32_t((b7/b4)*2ULL);
  x1=(p>>8)*(p>>8); x1=(x1*3038)>>16; x2=(-7357*p)>>16;
  p=p+((x1+x2+3791)>>4); pressurePa=p;
  return isfinite(temperatureC)&&temperatureC>-50&&temperatureC<100&&pressurePa>30000&&pressurePa<120000;
}

bool Barometer::readMsProm_(uint8_t index, uint16_t& value) {
  if(index>7)return false;
  const uint8_t cmd=uint8_t(0xA0 + index*2);
  Wire.beginTransmission(addr_); Wire.write(cmd);
  if(Wire.endTransmission(false)!=0)return false;
  if(Wire.requestFrom((int)addr_,2,true)!=2)return false;
  value=(uint16_t(Wire.read())<<8)|uint16_t(Wire.read());
  return true;
}

bool Barometer::detectMs5611_() {
  if(!writeCmd_(0x1E))return false; // RESET
  delay(4);
  uint16_t prom[8]{};
  for(uint8_t i=0;i<8;++i) if(!readMsProm_(i,prom[i]))return false;
  for(uint8_t i=1;i<=6;++i) if(prom[i]==0 || prom[i]==0xFFFF)return false;
  for(uint8_t i=1;i<=6;++i)c_[i]=prom[i];
  type_=Type::MS5611;
  return true;
}

bool Barometer::readMsAdc_(uint8_t conversionCmd, uint32_t& value) {
  if(!writeCmd_(conversionCmd))return false;
  delay(10); // OSR4096: margem sobre tempo maximo de conversao
  if(!writeCmd_(0x00))return false;
  if(Wire.requestFrom((int)addr_,3,true)!=3)return false;
  value=(uint32_t(Wire.read())<<16)|(uint32_t(Wire.read())<<8)|uint32_t(Wire.read());
  return value!=0 && value!=0xFFFFFFu;
}

bool Barometer::readMs5611_(float& temperatureC, int32_t& pressurePa) {
  uint32_t d1=0,d2=0;
  if(!readMsAdc_(0x48,d1) || !readMsAdc_(0x58,d2)) return false; // D1/D2 OSR4096

  const int64_t dT=int64_t(d2)-(int64_t(c_[5])<<8);
  int64_t temp=2000 + ((dT*int64_t(c_[6]))>>23);
  int64_t off=(int64_t(c_[2])<<16) + ((int64_t(c_[4])*dT)>>7);
  int64_t sens=(int64_t(c_[1])<<15) + ((int64_t(c_[3])*dT)>>8);

  int64_t t2=0,off2=0,sens2=0;
  if(temp<2000){
    t2=(dT*dT)>>31;
    const int64_t tm=temp-2000;
    off2=(5*tm*tm)>>1;
    sens2=(5*tm*tm)>>2;
    if(temp<-1500){
      const int64_t tm2=temp+1500;
      off2 += 7*tm2*tm2;
      sens2 += (11*tm2*tm2)>>1;
    }
  }
  temp-=t2; off-=off2; sens-=sens2;
  const int64_t p=((((int64_t(d1)*sens)>>21)-off)>>15); // Pa (0,01 mbar)
  temperatureC=float(temp)/100.0f;
  pressurePa=(int32_t)p;
  return isfinite(temperatureC)&&temperatureC>-50&&temperatureC<100&&pressurePa>30000&&pressurePa<120000;
}

bool Barometer::begin() {
  type_=Type::NONE; addr_=0;
  const uint8_t candidates[2]={Config::BARO_ADDR_1,Config::BARO_ADDR_2};
  for(uint8_t a:candidates){
    if(!present_(a))continue;
    addr_=a;
    if(detectBmp180_()){
      Serial.printf("[BARO] BMP180/BMP085 OK em 0x%02X.\n",addr_); return true;
    }
    type_=Type::NONE;
    if(detectMs5611_()){
      Serial.printf("[BARO] MS5611 OK em 0x%02X.\n",addr_); return true;
    }
    type_=Type::NONE;
  }
  addr_=0;
  Serial.println(F("[BARO] nao identificado (suporta BMP180/BMP085 e MS5611); vibracao continua sem ambiente."));
  return false;
}

bool Barometer::read(float& temperatureC, int32_t& pressurePa) {
  if(type_==Type::BMP180)return readBmp180_(temperatureC,pressurePa);
  if(type_==Type::MS5611)return readMs5611_(temperatureC,pressurePa);
  return false;
}

const char* Barometer::typeName() const {
  switch(type_){
    case Type::BMP180:return "BMP180/BMP085";
    case Type::MS5611:return "MS5611";
    default:return "NONE";
  }
}
