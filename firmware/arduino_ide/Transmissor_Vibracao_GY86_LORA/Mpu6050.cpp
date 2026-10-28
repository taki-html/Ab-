#include "Mpu6050.h"

bool Mpu6050::writeReg_(uint8_t r,uint8_t v){
  Wire.beginTransmission(Config::MPU_ADDR); Wire.write(r); Wire.write(v); return Wire.endTransmission()==0;
}
bool Mpu6050::readBytes_(uint8_t r,uint8_t* d,size_t n){
  Wire.beginTransmission(Config::MPU_ADDR); Wire.write(r); if(Wire.endTransmission(false)!=0)return false;
  const size_t got=Wire.requestFrom((int)Config::MPU_ADDR,(int)n,true); if(got!=n)return false;
  for(size_t i=0;i<n;++i)d[i]=Wire.read(); return true;
}
bool Mpu6050::begin(){
  // Wire.begin() e Wire.setClock() sao feitos uma unica vez no sketch principal,
  // pois o MPU6050 divide o barramento I2C com o BMP180 e o magnetometro do GY-86.
  uint8_t v=0; if(!readBytes_(0x75,&v,1))return false; who_=v;
  if(v!=0x68 && v!=0x69) return false;
  if(!writeReg_(0x6B,0x01))return false; // PLL X gyro
  delay(50);
  if(!writeReg_(0x19,0x00))return false; // 1 kHz com DLPF habilitado
  if(!writeReg_(0x1A,0x01))return false; // DLPF_CFG=1, accel BW ~184 Hz
  if(!writeReg_(0x1C,0x10))return false; // +/-8 g
  Serial.printf("[MPU6050] OK addr=0x%02X WHO_AM_I=0x%02X | +/-8g | DLPF~184Hz\n",Config::MPU_ADDR,who_);
  return true;
}
bool Mpu6050::read(AccelSample& s){
  uint8_t b[6]; if(!readBytes_(0x3B,b,6))return false;
  int16_t rx=(int16_t)((uint16_t(b[0])<<8)|b[1]);
  int16_t ry=(int16_t)((uint16_t(b[2])<<8)|b[3]);
  int16_t rz=(int16_t)((uint16_t(b[4])<<8)|b[5]);
  const float scale=Config::ACCEL_SCALE_CORRECTION/Config::ACCEL_LSB_PER_G;
  s.x=float(rx)*scale; s.y=float(ry)*scale; s.z=float(rz)*scale; return true;
}
