#include "Mpu6050.h"

bool Mpu6050::present_(uint8_t addr){
  Wire.beginTransmission(addr);
  return Wire.endTransmission()==0;
}

bool Mpu6050::writeReg_(uint8_t r,uint8_t v){
  Wire.beginTransmission(addr_); Wire.write(r); Wire.write(v); return Wire.endTransmission()==0;
}

bool Mpu6050::readBytes_(uint8_t r,uint8_t* d,size_t n){
  Wire.beginTransmission(addr_); Wire.write(r); if(Wire.endTransmission(false)!=0)return false;
  const size_t got=Wire.requestFrom((int)addr_,(int)n,true); if(got!=n)return false;
  for(size_t i=0;i<n;++i)d[i]=Wire.read(); return true;
}

bool Mpu6050::begin(){
  const uint8_t candidates[2]={0x68,0x69};
  bool found=false;
  for(uint8_t a:candidates){
    if(!present_(a))continue;
    addr_=a;
    uint8_t v=0;
    if(readBytes_(0x75,&v,1) && (v==0x68 || v==0x69)){who_=v;found=true;break;}
  }
  if(!found)return false;
  if(!writeReg_(0x6B,0x01))return false; // PLL X gyro
  delay(50);
  if(!writeReg_(0x19,0x00))return false; // 1 kHz com DLPF habilitado
  if(!writeReg_(0x1A,0x01))return false; // DLPF_CFG=1, accel BW ~184 Hz
  if(!writeReg_(0x1C,0x10))return false; // +/-8 g
  Serial.printf("[MPU6050] OK addr=0x%02X WHO_AM_I=0x%02X | +/-8g | DLPF~184Hz\n",addr_,who_);
  return true;
}

bool Mpu6050::read(AccelSample& s){
  uint8_t b[6]; if(!readBytes_(0x3B,b,6))return false;
  const int16_t rx=(int16_t)((uint16_t(b[0])<<8)|b[1]);
  const int16_t ry=(int16_t)((uint16_t(b[2])<<8)|b[3]);
  const int16_t rz=(int16_t)((uint16_t(b[4])<<8)|b[5]);
  const float scale=Config::ACCEL_SCALE_CORRECTION/Config::ACCEL_LSB_PER_G;
  s.x=float(rx)*scale; s.y=float(ry)*scale; s.z=float(rz)*scale; return true;
}
