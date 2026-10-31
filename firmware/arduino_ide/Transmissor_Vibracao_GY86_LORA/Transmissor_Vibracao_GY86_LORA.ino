#include <Arduino.h>
#include <Wire.h>
#include <esp_timer.h>
#include <esp_random.h>
#include <cmath>
#include "Config.h"
#include "Mpu6050.h"
#include "Barometer.h"
#include "VibrationAnalyzer.h"
#include "VibrationProfile.h"
#include "LoraSender.h"
#include "LoraProtocol.h"
#include "PersistentSequence.h"

static Mpu6050 mpu;
static Barometer baro;
static VibrationAnalyzer analyzer;
static VibrationProfile profile;
static LoraSender radio;
static PersistentSequence sequence;

static float sx[Config::FFT_SIZE], sy[Config::FFT_SIZE], sz[Config::FFT_SIZE];
static QueueHandle_t txQueue=nullptr;
static String serialLine;
static uint32_t nextReportAt=0;
static VibrationFrame lastFrame{};
static uint8_t lastStatus=NgProto::VIB_NO_BASELINE;
static float ambientTempC=NAN;
static int32_t pressurePa=0;
static bool environmentValid=false;
static uint32_t sampleOverruns=0;
static uint64_t bootId=0;

static uint64_t generateBootId(){
  uint64_t id=(uint64_t(esp_random())<<32)|uint64_t(esp_random());
  return id ? id : 1;
}

static int32_t mg(float g){return (int32_t)lroundf(g*1000.0f);}
static uint16_t p100(float v){float x=fmaxf(0,v)*100;return (uint16_t)(x>65535?65535:lroundf(x));}
static int16_t s100(float v){if(!isfinite(v))return 0;float x=v*100.0f;if(x>32767)x=32767;if(x<-32768)x=-32768;return (int16_t)lroundf(x);}

static bool i2cPresent(uint8_t addr){
  Wire.beginTransmission(addr);
  return Wire.endTransmission()==0;
}

static void scanI2C(){
  Serial.println(F("[I2C] varredura do GY-86:"));
  uint8_t count=0;
  for(uint8_t a=1;a<127;++a){
    if(i2cPresent(a)){
      ++count;
      const char* label="dispositivo";
      if(a==Config::MPU_ADDR)label="MPU6050";
      else if(a==Config::BARO_ADDR_1||a==Config::BARO_ADDR_2)label="barometro (BMP180/MS5611 possivel)";
      else if(a==Config::MAG_ADDR)label="magnetometro";
      Serial.printf("  0x%02X -> %s\n",a,label);
    }
  }
  if(!count)Serial.println(F("  nenhum dispositivo encontrado"));
}

static bool capture(){
  const int64_t period=1000000LL/Config::SAMPLE_RATE;
  int64_t target=esp_timer_get_time();
  for(size_t i=0;i<Config::FFT_SIZE;++i){
    int64_t now=esp_timer_get_time();
    while(now<target){
      const int64_t remaining=target-now;
      if(remaining>80)delayMicroseconds((uint32_t)(remaining-40));
      now=esp_timer_get_time();
    }
    if(now-target>period)++sampleOverruns;
    AccelSample a{};
    if(!mpu.read(a))return false;
    sx[i]=a.x;sy[i]=a.y;sz[i]=a.z;
    target+=period;
  }
  return true;
}

static void updateEnvironment(){
  float t=0;int32_t p=0;
  environmentValid=baro.read(t,p);
  if(environmentValid){ambientTempC=t;pressurePa=p;}
}

static NgProto::VibrationPacket makePacket(){
  NgProto::VibrationPacket p{};
  p.h.magic=NgProto::MAGIC;p.h.version=NgProto::VERSION;p.h.type=NgProto::PKT_VIBRATION;
  p.h.source=Config::NODE_ID;p.h.destination=Config::GATEWAY_NODE_ID;
  p.h.payload_size=sizeof(NgProto::VibrationPayload);p.h.boot_id=bootId;p.h.seq=sequence.next();
  p.p.rms_x_mg=mg(lastFrame.rms_g[0]);
  p.p.rms_y_mg=mg(lastFrame.rms_g[1]);
  p.p.rms_z_mg=mg(lastFrame.rms_g[2]);
  p.p.rms_vector_mg=mg(lastFrame.rms_vector_g);
  p.p.peak_mg=mg(lastFrame.peak_g);
  p.p.velocity_rms_mm_s_x100=(uint32_t)lroundf(fmaxf(0,lastFrame.velocity_rms_mm_s)*100);
  p.p.displacement_rms_um_x100=(uint32_t)lroundf(fmaxf(0,lastFrame.displacement_rms_um)*100);
  p.p.dominant_hz_x100=(uint32_t)lroundf(fmaxf(0,lastFrame.dominant_hz)*100);
  p.p.peak2_hz_x100=(uint32_t)lroundf(fmaxf(0,lastFrame.peak2_hz)*100);
  p.p.peak3_hz_x100=(uint32_t)lroundf(fmaxf(0,lastFrame.peak3_hz)*100);
  p.p.dominant_rpm=(uint32_t)lroundf(fmaxf(0,lastFrame.dominant_hz)*60);
  p.p.crest_factor_x100=p100(lastFrame.crest_factor);
  p.p.ambient_temp_c_x100=s100(ambientTempC);
  p.p.pressure_pa=environmentValid?(uint32_t)pressurePa:0;
  p.p.dominant_axis=lastFrame.dominant_axis;
  p.p.condition_status=lastStatus;
  p.p.environment_valid=environmentValid?1:0;
  p.p.machine_id=Config::MACHINE_ID;
  for(uint8_t i=0;i<NgProto::VIB_BANDS;++i)p.p.band_pct_x100[i]=p100(lastFrame.band_percent[i]);
  p.crc32=NgProto::packetCrc(p);
  return p;
}

static void radioTask(void*){
  NgProto::VibrationPacket p{};
  for(;;)if(xQueueReceive(txQueue,&p,portMAX_DELAY)==pdTRUE)radio.send(p);
}

static void help(){
  Serial.println(F("\nCOMANDOS:"));
  Serial.println(F("BASE START | BASE SAVE | BASE SHOW | BASE RESET"));
  Serial.println(F("ENV SHOW   -> temperatura/pressao do barometro"));
  Serial.println(F("I2C SCAN   -> lista dispositivos do GY-86"));
  Serial.println(F("REF SHOW   -> baseline/referencia da maquina"));
  Serial.println(F("HELP\n"));
}

static void cmd(String c){
  c.trim();c.toUpperCase();
  if(c=="BASE START"){profile.startLearning();return;}
  if(c=="BASE SAVE"){profile.saveLearning();return;}
  if(c=="BASE SHOW"||c=="REF SHOW"){profile.print();return;}
  if(c=="BASE RESET"){profile.reset();return;}
  if(c=="I2C SCAN"){scanI2C();return;}
  if(c=="ENV SHOW"){
    updateEnvironment();
    if(environmentValid)Serial.printf("[ENV] T=%.2f C | P=%.2f hPa\n",ambientTempC,pressurePa/100.0f);
    else Serial.println(F("[ENV] barometro indisponivel."));
    return;
  }
  if(c=="HELP"){help();return;}
  Serial.println(F("[CMD] desconhecido. HELP"));
}

static void pollSerial(){
  while(Serial.available()){
    char c=Serial.read();
    if(c=='\n'||c=='\r'){if(serialLine.length()){cmd(serialLine);serialLine="";}}
    else if(serialLine.length()<80)serialLine+=c;
  }
}

void setup(){
  Serial.begin(115200);delay(250);randomSeed(esp_random());
  bootId=generateBootId();
  Serial.println(F("=== NO VIBRACAO V8.1: ESP32 30 PINOS + GY-86 + FFT + LoRa SX1276 ==="));
  Serial.printf("Firmware=%s | Device=%s | %s | ponto=%s\n",Config::FIRMWARE_VERSION,Config::DEVICE_ID,Config::MACHINE_NAME,Config::MONITORING_POINT);
  Serial.printf("Boot=%08lX%08lX\n",(unsigned long)(bootId>>32),(unsigned long)(bootId&0xFFFFFFFFu));
  Serial.printf("I2C SDA=%d SCL=%d | LoRa SCK=%d MISO=%d MOSI=%d NSS=%d RST=%d DIO0=%d\n",
                Config::I2C_SDA,Config::I2C_SCL,Config::LORA_SCK,Config::LORA_MISO,Config::LORA_MOSI,
                Config::LORA_NSS,Config::LORA_RST,Config::LORA_DIO0);
  Serial.printf("Fs=%lu Hz N=%u res=%.4f Hz analise %.0f..%.0f Hz\n",
                (unsigned long)Config::SAMPLE_RATE,(unsigned)Config::FFT_SIZE,Config::FFT_RESOLUTION_HZ,
                Config::ANALYSIS_MIN_HZ,Config::ANALYSIS_MAX_HZ);

  Wire.begin(Config::I2C_SDA,Config::I2C_SCL);
  Wire.setClock(Config::I2C_CLOCK);
  scanI2C();
  if(!mpu.begin())while(true){Serial.println(F("[ERRO] MPU6050 - confira 3V3/GND/SDA21/SCL22; enderecos aceitos 0x68/0x69"));delay(2000);}
  baro.begin(); // opcional: detecta BMP180/BMP085 ou MS5611; vibracao continua se faltar
  Serial.printf("[BARO] tipo=%s\n",baro.typeName());
  profile.begin();
  sequence.begin("vib_seq81");

  if(!radio.begin())while(true){Serial.println(F("[ERRO] SX1276 - confira 3V3/GND/SPI/NSS13/RST14/DIO0=27 e antena"));delay(2000);}
  txQueue=xQueueCreate(4,sizeof(NgProto::VibrationPacket));
  if(!txQueue)while(true){Serial.println(F("[ERRO] fila LoRa"));delay(2000);}
  xTaskCreatePinnedToCore(radioTask,"lora_vib",4096,nullptr,1,nullptr,0);
  nextReportAt=millis()+Config::REPORT_INTERVAL_MS+random(0,Config::REPORT_JITTER_MS+1);
  help();
}

void loop(){
  pollSerial();
  if(!capture()){Serial.println(F("[MPU] erro leitura"));delay(10);return;}
  VibrationFrame f{};
  if(!analyzer.analyze(sx,sy,sz,Config::FFT_SIZE,f))return;
  lastFrame=f;
  if(profile.isLearning())profile.observe(f);
  lastStatus=profile.evaluate(f);

  static uint32_t lastLive=0;
  if(millis()-lastLive>=1000){
    lastLive=millis();
    Serial.printf("[VIB] RMS=%.3f g (%.2f m/s2) | vel=%.2f mm/s | desloc=%.2f um | f1=%.2f Hz f2=%.2f f3=%.2f | ~%.0f rpm | crest=%.2f | eixo=%c | %s | overrun=%lu\n",
      f.rms_vector_g,f.rms_vector_g*Config::G_M_S2,f.velocity_rms_mm_s,f.displacement_rms_um,
      f.dominant_hz,f.peak2_hz,f.peak3_hz,f.dominant_hz*60,
      f.crest_factor,"XYZ"[f.dominant_axis%3],NgProto::vibrationStatusName(lastStatus),(unsigned long)sampleOverruns);
  }

  if((int32_t)(millis()-nextReportAt)>=0){
    updateEnvironment();
    if(environmentValid)Serial.printf("[ENV] %.2f C | %.2f hPa\n",ambientTempC,pressurePa/100.0f);
    NgProto::VibrationPacket p=makePacket();
    if(xQueueSend(txQueue,&p,0)!=pdTRUE)Serial.println(F("[LORA] fila cheia; resumo descartado."));
    nextReportAt=millis()+Config::REPORT_INTERVAL_MS+random(0,Config::REPORT_JITTER_MS+1);
  }
}
