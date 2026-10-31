#include "DisplayManager.h"
#include "LoraProtocol.h"
#include <cmath>

void DisplayManager::begin(){
#if NOISE_LCD_ENABLE
  Wire.begin(Config::LCD_SDA,Config::LCD_SCL); lcd_.init(); lcd_.backlight(); lcd_.clear();
  lcd_.setCursor(0,0); lcd_.print("NoiseGuard LoRa"); lcd_.setCursor(0,1); lcd_.print("INMP441 915MHz");
#endif
}
void DisplayManager::update(const NoiseSafetyState&s,const NoiseSpectrumFrame&f){
#if NOISE_LCD_ENABLE
  if(millis()-last_<Config::LCD_REFRESH_MS)return;last_=millis();char l1[17],l2[17];
  if(std::isfinite(s.dba_slow))snprintf(l1,sizeof(l1),"%5.1fdBA %4.0fHz",s.dba_slow,f.dominant_hz);else snprintf(l1,sizeof(l1),"dBA --- %4.0fHz",f.dominant_hz);
  if(!s.safety_valid)snprintf(l2,sizeof(l2),"CALIBRAR dB(A)");
  else if(s.protection_status==NgProto::PROT_SELECT_EPI)snprintf(l2,sizeof(l2),"EPI NRR>=%.0fdB",s.required_nrrsf_db);
  else snprintf(l2,sizeof(l2),"Dose %6.1f%%",s.dose_pct);
  lcd_.setCursor(0,0);lcd_.print("                ");lcd_.setCursor(0,0);lcd_.print(l1);
  lcd_.setCursor(0,1);lcd_.print("                ");lcd_.setCursor(0,1);lcd_.print(l2);
#else
  (void)s;(void)f;
#endif
}
