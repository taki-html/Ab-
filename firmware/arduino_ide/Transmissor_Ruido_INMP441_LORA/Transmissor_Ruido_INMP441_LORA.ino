#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <cmath>
#include "Config.h"
#include "SoundSensor.h"
#include "NoiseSpectrum.h"
#include "DbACalibration.h"
#include "NoiseSafety.h"
#include "LoraSender.h"
#include "LoraProtocol.h"
#include "DisplayManager.h"
#include "PersistentSequence.h"

static SoundSensor sensor;
static NoiseSpectrum spectrum;
static DbACalibration calibration;
static NoiseSafety safety;
static LoraSender radio;
static DisplayManager display;
static QueueHandle_t txQueue=nullptr;
static float currentMetric=0.0f;
static NoiseSpectrumFrame currentSpectrum{};
static uint32_t nextReportAt=0;
static PersistentSequence sequence;
static String serialLine;

static int16_t s10(float v){ if(!std::isfinite(v))return 0; return (int16_t)lroundf(v*10.0f); }
static uint16_t u100(float v){ if(!std::isfinite(v)||v<=0)return 0; float x=v*100.0f; return (uint16_t)(x>65535?65535:lroundf(x)); }

static NgProto::NoisePacket makePacket() {
  NgProto::NoisePacket pkt{};
  pkt.h.magic=NgProto::MAGIC; pkt.h.version=NgProto::VERSION; pkt.h.type=NgProto::PKT_NOISE;
  pkt.h.source=Config::NODE_ID; pkt.h.destination=Config::GATEWAY_NODE_ID; pkt.h.seq=sequence.next();
  const auto& s=safety.state();
  pkt.p.dba_slow_x10=s10(s.dba_slow);
  pkt.p.laeq_shift_x10=s10(s.laeq_shift);
  pkt.p.dba_max_x10=s10(s.dba_max);
  pkt.p.dominant_hz_x10=(uint32_t)lroundf(fmaxf(0,currentSpectrum.dominant_hz)*10.0f);
  pkt.p.dose_pct_x100=(uint32_t)lroundf(fmaxf(0,s.dose_pct)*100.0f);
  pkt.p.max_exposure_minutes=s.max_exposure_minutes;
  pkt.p.remaining_minutes=s.remaining_minutes;
  pkt.p.required_nrrsf_x10=s10(s.required_nrrsf_db);
  pkt.p.configured_nrrsf_x10=s10(s.configured_nrrsf_db);
  pkt.p.protected_dba_x10=s10(s.protected_dba);
  pkt.p.limit_status=s.limit_status;
  pkt.p.protection_status=s.protection_status;
  pkt.p.user_calibrated=calibration.userCalibrated()?1:0;
  pkt.p.area_id=Config::AREA_ID;
  for(uint8_t i=0;i<NgProto::NOISE_BANDS;++i) pkt.p.band_pct_x100[i]=u100(currentSpectrum.band_percent[i]);
  pkt.crc32=NgProto::packetCrc(pkt);
  return pkt;
}

static void radioTask(void*) {
  NgProto::NoisePacket pkt{};
  for(;;) if (xQueueReceive(txQueue,&pkt,portMAX_DELAY)==pdTRUE) radio.send(pkt);
}

static void printHelp(){
  Serial.println(F("\nCOMANDOS:"));
  Serial.println(F("CAL P1 70.0 | CAL P2 90.0 | CAL SAVE | CAL SHOW | CAL RESET"));
  Serial.println(F("SHIFT RESET  -> zera LAeq/dose para uma nova jornada"));
  Serial.println(F("EPI SHOW     -> mostra NRRsf configurado"));
  Serial.println(F("HELP\n"));
}

static void handleCommand(String c){
  c.trim(); String u=c; u.toUpperCase();
  if(u.startsWith("CAL P1 ")){ calibration.setPoint(1,currentMetric,u.substring(7).toFloat()); return; }
  if(u.startsWith("CAL P2 ")){ calibration.setPoint(2,currentMetric,u.substring(7).toFloat()); return; }
  if(u=="CAL SAVE"){calibration.calculateAndSave();return;}
  if(u=="CAL SHOW"){calibration.printStatus();return;}
  if(u=="CAL RESET"){calibration.reset();return;}
  if(u=="SHIFT RESET"){safety.resetShift();return;}
  if(u=="EPI SHOW"){
    Serial.printf("[EPI] %s | NRRsf=%.1f dB | alvo protegido=%.1f dB(A)\n",Config::PROTECTOR_NAME,Config::PROTECTOR_NRR_SF_DB,Config::PROTECTED_TARGET_DBA); return;
  }
  if(u=="HELP"){printHelp();return;}
  Serial.println(F("[CMD] desconhecido. HELP"));
}

static void pollSerial(){
  while(Serial.available()){
    char c=(char)Serial.read();
    if(c=='\n'||c=='\r'){if(serialLine.length()){handleCommand(serialLine);serialLine="";}}
    else if(serialLine.length()<80) serialLine+=c;
  }
}

void setup(){
  Serial.begin(115200); delay(200); randomSeed(esp_random());
  Serial.println(F("=== NO RUIDO OCUPACIONAL: INMP441 + FFT + LoRa SX1276 ==="));
  Serial.printf("Device=%s | ponto=%s\n",Config::DEVICE_ID,Config::MONITORING_POINT);
  Serial.printf("FFT=%u | Fs=%lu | resolucao=%.3f Hz | A-weighting + SLOW\n",(unsigned)Config::FFT_SIZE,(unsigned long)Config::SAMPLE_RATE,Config::FFT_RESOLUTION_HZ);
  calibration.begin(); calibration.printStatus(); safety.resetShift(); display.begin(); sequence.begin("noise_seq7");
  if(!sensor.begin()) while(true){Serial.println(F("[ERRO] INMP441"));delay(2000);}
  if(!radio.begin()) while(true){Serial.println(F("[ERRO] SX1276 - confira 3V3/SPI/antena"));delay(2000);}
  txQueue=xQueueCreate(4,sizeof(NgProto::NoisePacket));
  xTaskCreatePinnedToCore(radioTask,"lora_noise",4096,nullptr,1,nullptr,0);
  nextReportAt=millis()+Config::REPORT_INTERVAL_MS+random(0,Config::REPORT_JITTER_MS+1);
  printHelp();
}

void loop(){
  pollSerial();
  const uint32_t t0=millis();
  if(!sensor.readWindow()) return;
  NoiseSpectrumFrame f{};
  if(!spectrum.analyze(sensor.samples(),sensor.sampleCount(),f)) return;
  currentSpectrum=f; currentMetric=f.a_weighted_rms_fs;
  const float dba=calibration.convert(currentMetric);
  const float dt=float(Config::FFT_SIZE)/float(Config::SAMPLE_RATE);
  safety.update(dba,dt);
  display.update(safety.state(),currentSpectrum);

  static uint32_t lastLive=0;
  if(millis()-lastLive>=1000){
    lastLive=millis(); const auto&s=safety.state();
    Serial.printf("[RUIDO] %.1f dB(A) SLOW | LAeq=%.1f | max=%.1f | FFT=%.1f Hz | dose=%.2f%% | limite=%s | EPI=%s\n",
      s.dba_slow,s.laeq_shift,s.dba_max,f.dominant_hz,s.dose_pct,
      NgProto::noiseStatusName(s.limit_status),NgProto::protectionStatusName(s.protection_status));
  }

  if((int32_t)(millis()-nextReportAt)>=0){
    NgProto::NoisePacket pkt=makePacket();
    if(xQueueSend(txQueue,&pkt,0)!=pdTRUE) Serial.println(F("[LORA] fila cheia; resumo descartado."));
    nextReportAt=millis()+Config::REPORT_INTERVAL_MS+random(0,Config::REPORT_JITTER_MS+1);
  }
  (void)t0;
}
