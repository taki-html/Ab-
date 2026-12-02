#include <Arduino.h>
#include <SPI.h>
#include <LoRa.h>
#include <WiFi.h>
#include <WebServer.h>
#include <MQTT.h>
#include <ArduinoJson.h>
#include <time.h>
#include <esp_random.h>
#include <esp_system.h>
#include <atomic>
#include <cstring>
#include "Config.h"
#include "LoraProtocol.h"
#include <esp_timer.h>
struct GatewayItem;

static constexpr int LED_STATUS = 13;
static constexpr uint64_t LED_PULSE_US = 500000;

static esp_timer_handle_t ledTimer = nullptr;

static_assert(
  LED_STATUS != Config::LORA_NSS &&
  LED_STATUS != Config::LORA_RST &&
  LED_STATUS != Config::LORA_SCK &&
  LED_STATUS != Config::LORA_MISO &&
  LED_STATUS != Config::LORA_MOSI &&
  LED_STATUS != Config::LORA_DIO0,
  "Conflito entre LED e LoRa"
);

static void ledOff(void*) {
  digitalWrite(LED_STATUS, LOW);
}

static void piscarLed() {
  if (ledTimer == nullptr) return;

  esp_timer_stop(ledTimer);

  digitalWrite(LED_STATUS, HIGH);

  if (esp_timer_start_once(ledTimer, LED_PULSE_US) != ESP_OK) {
    digitalWrite(LED_STATUS, LOW);
  }
}

struct GatewayItem {
  uint8_t type=0;
  int rssi=0;
  float snr=0;
  uint32_t received_unix=0;
  NgProto::NoisePacket noise{};
  NgProto::VibrationPacket vib{};
};

static QueueHandle_t q=nullptr;
static WebServer server(80);
static WiFiClient mqttNet;
static MQTTClient mqtt(256,256);

static uint32_t rxNoise=0,rxVib=0,crcErrors=0,queueDrops=0,mqttPublished=0,mqttFailures=0;
struct NodeRxState {
  bool initialized=false;
  uint64_t boot_id=0;
  uint32_t last_seq=0;
};
static NodeRxState nodeRx[256]{};
static uint64_t gatewayBootId=0;
static volatile bool mqttOnline=false;
static uint32_t lastMqttAttempt=0;
static bool ntpStarted=false;

// Camada de diagnostico independente do protocolo LoRa/MQTT.
// DIAG V2: teste SPI somente leitura; GPIO5 alternativo exige autorizacao manual.
// Mantem protocolo, credenciais e Config.h; nao envia pacotes de teste.
static constexpr uint32_t DIAG_INTERVAL_MS=5000;
static std::atomic<bool> diagLoraOk{false};
static int diagActiveNss=Config::LORA_NSS;
static uint32_t diagActiveSpi=0;
static uint32_t diagLastLoraAttempt=0;
static constexpr uint32_t DIAG_LORA_RETRY_MS=30000;
static constexpr int DIAG_ALT_NSS=5;
static constexpr uint32_t DIAG_SPI_HZ[]={4000000,1000000,500000,8000000};
static bool diagNetTaskOk=false;
static std::atomic<uint32_t> diagNetBeatMs{0};

static void diagStep(const char* step){
  Serial.printf("[DIAG %lu ms] %s | heap=%lu bytes\n",
                (unsigned long)millis(),step,(unsigned long)ESP.getFreeHeap());
  Serial.flush(); // Apenas nos checkpoints de inicializacao.
}

static void diagStatus(const char* state){
  const uint32_t netBeat=diagNetBeatMs.load(std::memory_order_relaxed);
  const uint32_t now=millis();
  Serial.printf("[DIAG] %s | uptime=%lu s | heap=%lu | heap_min=%lu\n",
                state,(unsigned long)(now/1000),
                (unsigned long)ESP.getFreeHeap(),(unsigned long)ESP.getMinFreeHeap());
  Serial.printf("[DIAG] LoRa=%s | WiFi_status=%d | IP=%s | MQTT=%s | NTP=%s\n",
                diagLoraOk.load()?"OK":"NAO INICIADO",(int)WiFi.status(),
                WiFi.localIP().toString().c_str(),
                !Config::MQTT_ENABLE?"DESABILITADO":(mqttOnline?"ONLINE":"OFFLINE"),
                time(nullptr)>1700000000?"OK":"PENDENTE");
  Serial.printf("[DIAG] fila=%u/32 | ruido=%lu | vibracao=%lu | CRC/invalidos=%lu | drops=%lu\n",
                q?(unsigned)uxQueueMessagesWaiting(q):0u,
                (unsigned long)rxNoise,(unsigned long)rxVib,
                (unsigned long)crcErrors,(unsigned long)queueDrops);
  if(diagNetTaskOk && netBeat!=0){
    Serial.printf("[DIAG] tarefa MQTT: ultimo ciclo ha %lu ms\n",(unsigned long)(now-netBeat));
  }else{
    Serial.printf("[DIAG] tarefa MQTT: %s\n",diagNetTaskOk?"AGUARDANDO PRIMEIRO CICLO":"NAO INICIADA");
  }
  Serial.printf("[DIAG V2] NSS=%d | SPI=%lu Hz | DIO0 configurado=%d\n",
                diagActiveNss,(unsigned long)diagActiveSpi,Config::LORA_DIO0);
  if(WiFi.status()==WL_CONNECTED)Serial.printf("[DIAG] WiFi RSSI=%ld dBm\n",(long)WiFi.RSSI());
}

// Leitura passiva do registrador RegVersion do SX1276 (0x42).
// Executada apenas se LoRa.begin falhar; sem transmissao de radio.
static uint8_t diagReadRadioVersion(int nss,uint32_t hz){
  SPI.beginTransaction(SPISettings(hz,MSBFIRST,SPI_MODE0));
  digitalWrite(nss,LOW);
  SPI.transfer(0x42);
  const uint8_t version=SPI.transfer(0x00);
  digitalWrite(nss,HIGH);
  SPI.endTransaction();
  return version;
}


static uint32_t unixNow(){
  const time_t t=time(nullptr);
  return t>1700000000 ? (uint32_t)t : 0;
}

static String isoUtc(uint32_t epoch){
  if(!epoch)return "";
  time_t t=(time_t)epoch;struct tm tmv{};
  gmtime_r(&t,&tmv);
  char b[28];
  snprintf(b,sizeof(b),"%04d-%02d-%02dT%02d:%02d:%02dZ",tmv.tm_year+1900,tmv.tm_mon+1,tmv.tm_mday,tmv.tm_hour,tmv.tm_min,tmv.tm_sec);
  return String(b);
}

static uint64_t generateBootId(){
  uint64_t id=(uint64_t(esp_random())<<32)|uint64_t(esp_random());
  return id ? id : 1;
}

static String bootIdHex(uint64_t id){
  char b[17];
  snprintf(b,sizeof(b),"%08lX%08lX",(unsigned long)(id>>32),(unsigned long)(id&0xFFFFFFFFu));
  return String(b);
}

// Retorna YYYYMMDDT (T=1,2,3). 0 = NTP ainda indisponivel.
static uint32_t currentShiftId(){
  const uint32_t epoch=unixNow();
  if(!epoch)return 0;
  int64_t localEpoch=int64_t(epoch)+int64_t(Config::SHIFT_LOCAL_UTC_OFFSET_SECONDS);
  time_t localTime=(time_t)localEpoch;
  struct tm tmv{};
  gmtime_r(&localTime,&tmv);
  uint8_t shift=0;
  if(tmv.tm_hour>=Config::SHIFT_3_START_H)shift=3;
  else if(tmv.tm_hour>=Config::SHIFT_2_START_H)shift=2;
  else if(tmv.tm_hour>=Config::SHIFT_1_START_H)shift=1;
  else {
    shift=3;
    localTime-=86400;
    gmtime_r(&localTime,&tmv);
  }
  const uint32_t ymd=uint32_t(tmv.tm_year+1900)*10000u+uint32_t(tmv.tm_mon+1)*100u+uint32_t(tmv.tm_mday);
  return ymd*10u+shift;
}

static void ensureNtp(){
  if(WiFi.status()==WL_CONNECTED && !ntpStarted){
    configTime(0,0,"pool.ntp.org","time.google.com");
    ntpStarted=true;
    Serial.println(F("[NTP] sincronizacao iniciada."));
  }
}

static bool wifiConnect(){
  diagStep("WiFi: configurando modo STA e IP fixo");
  WiFi.mode(WIFI_STA);WiFi.setSleep(false);
  IPAddress ip(Config::IP1,Config::IP2,Config::IP3,Config::IP4);
  IPAddress gw(Config::GW1,Config::GW2,Config::GW3,Config::GW4);
  IPAddress mask(255,255,255,0),dns(8,8,8,8);
  if(!WiFi.config(ip,gw,mask,dns))Serial.println(F("[WIFI] falha ao aplicar IP fixo."));
  diagStep("WiFi: iniciando conexao (limite original de 15 s)");
  WiFi.begin(WIFI_SSID,WIFI_PASS);
  const uint32_t t=millis();
  while(WiFi.status()!=WL_CONNECTED&&millis()-t<15000){delay(250);Serial.print('.');}
  Serial.println();
  if(WiFi.status()==WL_CONNECTED){
    Serial.printf("[WIFI] OK | SSID=%s | IP=%s | gateway=%s\n",WIFI_SSID,WiFi.localIP().toString().c_str(),WiFi.gatewayIP().toString().c_str());
    ensureNtp();
    return true;
  }
  Serial.println(F("[WIFI] offline; recepcao LoRa continua."));
  Serial.printf("[DIAG] WiFi: status=%d; confira rede 2.4 GHz, credenciais e IP fixo\n",(int)WiFi.status());
  return false;
}

// Apenas pinos SPI conhecidos e NSS confirmado no Config.h sao testados automaticamente.
// O GPIO5 alternativo fica como entrada ate o operador confirmar que e seguro aciona-lo.
static bool loraBegin(int nss){
  diagLastLoraAttempt=millis();
  diagActiveNss=nss;diagActiveSpi=0;
  pinMode(Config::LORA_NSS,OUTPUT);digitalWrite(Config::LORA_NSS,HIGH);
  pinMode(nss,OUTPUT);digitalWrite(nss,HIGH);
  pinMode(Config::LORA_RST,OUTPUT);digitalWrite(Config::LORA_RST,HIGH);
  // NSS e controlado por software, sem chip select automatico.
  SPI.begin(Config::LORA_SCK,Config::LORA_MISO,Config::LORA_MOSI,-1);
  digitalWrite(Config::LORA_RST,LOW);delay(20);
  digitalWrite(Config::LORA_RST,HIGH);delay(30);
  Serial.printf("[DIAG V2] Testando NSS=%d | RST=%d | SCK=%d MISO=%d MOSI=%d\n",
                nss,Config::LORA_RST,Config::LORA_SCK,Config::LORA_MISO,Config::LORA_MOSI);
  for(uint32_t hz:DIAG_SPI_HZ){
    uint8_t v[3];
    for(unsigned i=0;i<3;++i){v[i]=diagReadRadioVersion(nss,hz);delay(5);}
    Serial.printf("[SPI] NSS=%d | %lu Hz | RegVersion: 0x%02X 0x%02X 0x%02X | %s\n",
                  nss,(unsigned long)hz,(unsigned)v[0],(unsigned)v[1],(unsigned)v[2],
                  (v[0]==0x12&&v[1]==0x12&&v[2]==0x12)?"OK":"SEM IDENTIFICACAO VALIDA");
    if(v[0]!=0x12||v[1]!=0x12||v[2]!=0x12)continue;
    LoRa.setPins(nss,Config::LORA_RST,Config::LORA_DIO0);
    LoRa.setSPIFrequency(hz);
    if(!LoRa.begin(Config::LORA_FREQUENCY_HZ)){
      Serial.println(F("[DIAG V2] ID valido, mas LoRa.begin falhou apos reset; tentando proxima velocidade."));
      continue;
    }
    LoRa.setTxPower(Config::LORA_TX_POWER_DBM);
    LoRa.setSpreadingFactor(Config::LORA_SF);
    LoRa.setSignalBandwidth(Config::LORA_BW);
    LoRa.setCodingRate4(Config::LORA_CR_DENOM);
    LoRa.setPreambleLength(8);
    LoRa.setSyncWord(Config::LORA_SYNC_WORD);
    LoRa.enableCrc();LoRa.receive();
    diagActiveSpi=hz;
    Serial.printf("[LORA] 915 MHz OK | NSS=%d | SPI=%lu Hz | protocolo V%u | sync=0x%02X\n",
                  nss,(unsigned long)hz,NgProto::VERSION,Config::LORA_SYNC_WORD);
    return true;
  }
  digitalWrite(nss,HIGH);
  if(nss!=Config::LORA_NSS)pinMode(nss,INPUT);
  diagActiveNss=Config::LORA_NSS;
  Serial.println(F("[ERRO] Radio nao identificado. WiFi/HTTP/MQTT continuam; teste de NSS original sera repetido em 30 s."));
  return false;
}

static void diagSerialCommands(){
  // Buffer fixo, nao bloqueante; comandos terminados por NL ou CR.
  static char cmd[24];static size_t len=0;static bool overflow=false;
  while(Serial.available()){
    const char c=(char)Serial.read();
    if(c=='\r'||c=='\n'){
      if(!overflow&&len){
        cmd[len]='\0';
        if(!strcmp(cmd,"STATUS"))diagStatus("STATUS MANUAL");
        else if(!strcmp(cmd,"RETRY")&&!diagLoraOk.load())diagLoraOk=loraBegin(Config::LORA_NSS);
        else if(!strcmp(cmd,"NSS5")&&!diagLoraOk.load()){
          // Comando opt-in: operador verificou que GPIO5 pode ser acionado como CS.
          if(DIAG_ALT_NSS==Config::LORA_SCK||DIAG_ALT_NSS==Config::LORA_MISO||
             DIAG_ALT_NSS==Config::LORA_MOSI||DIAG_ALT_NSS==Config::LORA_RST||
             DIAG_ALT_NSS==Config::LORA_DIO0||DIAG_ALT_NSS==Config::LORA_NSS){
            Serial.println(F("[DIAG V2] GPIO5 ja reservado no Config.h; teste bloqueado."));
          }else diagLoraOk=loraBegin(DIAG_ALT_NSS);
        }else Serial.println(F("[DIAG V2] STATUS | RETRY (radio offline) | NSS5 (somente apos confirmar GPIO5 seguro)."));
      }
      len=0;overflow=false;
    }else if(!overflow){if(len<sizeof(cmd)-1)cmd[len++]=c;else overflow=true;}
  }
}

static void ack(uint8_t dest,uint64_t ackedBootId,uint32_t seq,uint8_t type,int rssi,float snr){
  NgProto::AckPacket a{};
  a.h.magic=NgProto::MAGIC;
  a.h.version=NgProto::VERSION;
  a.h.type=NgProto::PKT_ACK;
  a.h.source=Config::NODE_ID;
  a.h.destination=dest;
  a.h.payload_size=sizeof(NgProto::AckPayload);
  a.h.boot_id=gatewayBootId;
  a.h.seq=seq;
  a.p.acked_boot_id=ackedBootId;
  a.p.acked_seq=seq;
  a.p.current_shift_id=currentShiftId();
  a.p.acked_type=type;
  a.p.rssi_dbm=(int16_t)rssi;
  a.p.snr_x10=(int16_t)lroundf(snr*10);
  a.crc32=NgProto::packetCrc(a);
  LoRa.idle();
  if(LoRa.beginPacket()){LoRa.write((const uint8_t*)&a,sizeof(a));LoRa.endPacket();}
  LoRa.receive();
}

static bool seqIsNew(uint32_t seq,uint32_t last){
  return last==0 || (int32_t)(seq-last)>0;
}

static bool packetIsDuplicate(uint8_t source,uint64_t bootId,uint32_t seq){
  const NodeRxState& st=nodeRx[source];
  if(!st.initialized || st.boot_id!=bootId)return false;
  return !seqIsNew(seq,st.last_seq);
}

static void markPacketAccepted(uint8_t source,uint64_t bootId,uint32_t seq){
  NodeRxState& st=nodeRx[source];
  st.initialized=true;
  st.boot_id=bootId;
  st.last_seq=seq;
}

static String noiseTopic(uint8_t areaId){
  char b[96];snprintf(b,sizeof(b),"%s/%02u/ruido",Config::TOPIC_NOISE_PREFIX,areaId);return String(b);
}
static String vibrationTopic(uint8_t machineId){
  char b[96];snprintf(b,sizeof(b),"%s/%02u/vibracao",Config::TOPIC_VIBRATION_PREFIX,machineId);return String(b);
}

static void addCommonJson(JsonDocument& doc,const GatewayItem&i,const char* sensorType,const String& deviceId,uint8_t nodeId,uint64_t bootId,uint32_t seq){
  doc["schema_version"]=NgProto::VERSION;
  doc["sensor_type"]=sensorType;
  doc["device_id"]=deviceId;
  doc["gateway_id"]=Config::GATEWAY_ID;
  doc["node_id"]=nodeId;
  doc["boot_id"]=bootIdHex(bootId);
  doc["seq"]=seq;
  doc["timestamp_unix"]=i.received_unix;
  doc["timestamp_valid"]=i.received_unix!=0;
  const String iso=isoUtc(i.received_unix);
  if(iso.length())doc["timestamp_utc"]=iso;else doc["timestamp_utc"]=nullptr;
  doc["transport"]="LORA_SX1276";
  doc["radio_rssi_dbm"]=i.rssi;
  doc["radio_snr_db"]=i.snr;
  doc["packet_crc_valid"]=true;
}

static String noiseJson(const GatewayItem&i){
  const auto&p=i.noise;const auto&d=p.p;
  JsonDocument doc;
  char dev[40];snprintf(dev,sizeof(dev),"RUIDO_FABRICA_%02u",d.area_id);
  addCommonJson(doc,i,"NOISE",String(dev),p.h.source,p.h.boot_id,p.h.seq);
  doc["area_id"]=d.area_id;
  if(d.shift_id)doc["shift_id"]=d.shift_id;else doc["shift_id"]=nullptr;
  doc["spl_dba_slow"]=d.dba_slow_x10/10.0f;
  doc["laeq_dba"]=d.laeq_shift_x10/10.0f;
  doc["max_dba"]=d.dba_max_x10/10.0f;
  doc["dominant_frequency_hz"]=d.dominant_hz_x10/10.0f;
  const bool calibrated=d.user_calibrated!=0;
  doc["calibration_valid"]=calibrated;
  doc["safety_valid"]=calibrated;
  doc["calibration_source"]=calibrated?"USER":"DATASHEET_APPROX";
  doc["exposure_status"]=NgProto::noiseStatusName(d.limit_status);
  doc["protector_status"]=NgProto::protectionStatusName(d.protection_status);
  if(calibrated){
    doc["nr15_dose_pct"]=d.dose_pct_x100/100.0f;
    if(d.max_exposure_minutes!=0xFFFF)doc["max_exposure_minutes"]=d.max_exposure_minutes;else doc["max_exposure_minutes"]=nullptr;
    if(d.remaining_minutes!=0xFFFF)doc["remaining_minutes"]=d.remaining_minutes;else doc["remaining_minutes"]=nullptr;
    doc["required_attenuation_db"]=d.required_nrrsf_x10/10.0f;
    doc["protector_nrrsf_db"]=d.configured_nrrsf_x10/10.0f;
    doc["estimated_protected_dba"]=d.protected_dba_x10/10.0f;
  }else{
    doc["nr15_dose_pct"]=nullptr;
    doc["max_exposure_minutes"]=nullptr;
    doc["remaining_minutes"]=nullptr;
    doc["required_attenuation_db"]=nullptr;
    doc["protector_nrrsf_db"]=d.configured_nrrsf_x10/10.0f;
    doc["estimated_protected_dba"]=nullptr;
  }
  doc["fft_sample_rate_hz"]=32000;
  doc["fft_size"]=2048;
  doc["fft_resolution_hz"]=15.625f;
  static const char* BAND_KEYS[NgProto::NOISE_BANDS]={
    "noise_band_31_125_pct","noise_band_125_250_pct","noise_band_250_500_pct","noise_band_500_1000_pct",
    "noise_band_1000_2000_pct","noise_band_2000_4000_pct","noise_band_4000_8000_pct","noise_band_8000_15000_pct"};
  for(uint8_t b=0;b<NgProto::NOISE_BANDS;++b)doc[BAND_KEYS[b]]=d.band_pct_x100[b]/100.0f;
  String out;serializeJson(doc,out);return out;
}

static String vibJson(const GatewayItem&i){
  const auto&p=i.vib;const auto&d=p.p;
  JsonDocument doc;
  char dev[44];snprintf(dev,sizeof(dev),"VIBRACAO_MAQUINA_%02u",d.machine_id);
  addCommonJson(doc,i,"VIBRATION",String(dev),p.h.source,p.h.boot_id,p.h.seq);
  doc["machine_id"]=d.machine_id;
  doc["rms_x_g"]=d.rms_x_mg/1000.0f;
  doc["rms_y_g"]=d.rms_y_mg/1000.0f;
  doc["rms_z_g"]=d.rms_z_mg/1000.0f;
  doc["rms_vector_g"]=d.rms_vector_mg/1000.0f;
  doc["rms_vector_m_s2"]=(d.rms_vector_mg/1000.0f)*9.80665f;
  doc["peak_g"]=d.peak_mg/1000.0f;
  doc["velocity_rms_mm_s_est"]=d.velocity_rms_mm_s_x100/100.0f;
  doc["displacement_rms_um_est"]=d.displacement_rms_um_x100/100.0f;
  doc["dominant_frequency_hz"]=d.dominant_hz_x100/100.0f;
  doc["peak_2_frequency_hz"]=d.peak2_hz_x100/100.0f;
  doc["peak_3_frequency_hz"]=d.peak3_hz_x100/100.0f;
  doc["dominant_rpm_est"]=d.dominant_rpm;
  doc["crest_factor"]=d.crest_factor_x100/100.0f;
  char axis[2]={"XYZ"[d.dominant_axis%3],'\0'};doc["dominant_axis"]=axis;
  doc["condition_status"]=NgProto::vibrationStatusName(d.condition_status);
  doc["environment_valid"]=d.environment_valid!=0;
  if(d.environment_valid){
    doc["ambient_temperature_c"]=d.ambient_temp_c_x100/100.0f;
    doc["pressure_hpa"]=d.pressure_pa/100.0f;
  }else{
    doc["ambient_temperature_c"]=nullptr;
    doc["pressure_hpa"]=nullptr;
  }
  doc["fft_sample_rate_hz"]=1000;
  doc["fft_size"]=1024;
  doc["fft_resolution_hz"]=0.9765625f;
  static const char* BAND_KEYS[NgProto::VIB_BANDS]={
    "vib_band_5_10_pct","vib_band_10_25_pct","vib_band_25_50_pct",
    "vib_band_50_100_pct","vib_band_100_150_pct","vib_band_150_180_pct"};
  for(uint8_t b=0;b<NgProto::VIB_BANDS;++b)doc[BAND_KEYS[b]]=d.band_pct_x100[b]/100.0f;
  String out;serializeJson(doc,out);return out;
}

static void printNoiseSummary(const GatewayItem&i){
  const auto&d=i.noise.p;
  Serial.println(F("\n========== RX RUIDO =========="));
  Serial.printf("Area      : %u | Node %u | Seq %lu | Boot %s\n",d.area_id,i.noise.h.source,(unsigned long)i.noise.h.seq,bootIdHex(i.noise.h.boot_id).c_str());
  Serial.printf("Jornada   : %lu\n",(unsigned long)d.shift_id);
  Serial.printf("Som       : %.1f dB(A) | LAeq %.1f | Max %.1f\n",d.dba_slow_x10/10.0f,d.laeq_shift_x10/10.0f,d.dba_max_x10/10.0f);
  Serial.printf("FFT       : %.1f Hz | Calibrado: %s\n",d.dominant_hz_x10/10.0f,d.user_calibrated?"SIM":"NAO");
  if(d.user_calibrated)Serial.printf("Dose NR15 : %.2f%% | Situacao %s | EPI %s\n",d.dose_pct_x100/100.0f,NgProto::noiseStatusName(d.limit_status),NgProto::protectionStatusName(d.protection_status));
  else Serial.println(F("Seguranca : NAO VALIDA ate calibrar com instrumento de referencia"));
  Serial.printf("LoRa      : RSSI %d dBm | SNR %.1f dB\n",i.rssi,i.snr);
  const String ts=isoUtc(i.received_unix);Serial.printf("Data UTC  : %s\n",ts.length()?ts.c_str():"NTP aguardando");
  Serial.println(F("=============================="));
}

static void printVibSummary(const GatewayItem&i){
  const auto&d=i.vib.p;
  Serial.println(F("\n======== RX VIBRACAO ========="));
  Serial.printf("Maquina   : %u | Node %u | Seq %lu | Boot %s\n",d.machine_id,i.vib.h.source,(unsigned long)i.vib.h.seq,bootIdHex(i.vib.h.boot_id).c_str());
  Serial.printf("RMS       : %.4f g | %.3f m/s2\n",d.rms_vector_mg/1000.0f,(d.rms_vector_mg/1000.0f)*9.80665f);
  Serial.printf("Velocidade: %.2f mm/s | Deslocamento: %.2f um\n",d.velocity_rms_mm_s_x100/100.0f,d.displacement_rms_um_x100/100.0f);
  Serial.printf("FFT       : %.2f / %.2f / %.2f Hz | ~%lu rpm\n",d.dominant_hz_x100/100.0f,d.peak2_hz_x100/100.0f,d.peak3_hz_x100/100.0f,(unsigned long)d.dominant_rpm);
  Serial.printf("Condicao  : %s | eixo %c | crest %.2f\n",NgProto::vibrationStatusName(d.condition_status),"XYZ"[d.dominant_axis%3],d.crest_factor_x100/100.0f);
  if(d.environment_valid)Serial.printf("Ambiente  : %.2f C | %.2f hPa\n",d.ambient_temp_c_x100/100.0f,d.pressure_pa/100.0f);
  Serial.printf("LoRa      : RSSI %d dBm | SNR %.1f dB\n",i.rssi,i.snr);
  const String ts=isoUtc(i.received_unix);Serial.printf("Data UTC  : %s\n",ts.length()?ts.c_str():"NTP aguardando");
  Serial.println(F("=============================="));
}

static void publishGatewayStatus();

static bool mqttConnect(){
  if(!Config::MQTT_ENABLE||WiFi.status()!=WL_CONNECTED)return false;
  if(mqtt.connected()){mqttOnline=true;return true;}
  if(millis()-lastMqttAttempt<Config::MQTT_RECONNECT_MS)return false;
  lastMqttAttempt=millis();
  const uint64_t chip=ESP.getEfuseMac();
  char clientId[40];snprintf(clientId,sizeof(clientId),"%s-%04X",Config::GATEWAY_ID,(unsigned)(chip&0xFFFF));
  bool ok=false;
  if(strlen(MQTT_USER))ok=mqtt.connect(clientId,MQTT_USER,MQTT_PASS);
  else ok=mqtt.connect(clientId);
  mqttOnline=ok;
  if(ok){
    Serial.printf("[MQTT] conectado em %s:%u | client=%s | QoS=%u\n",MQTT_BROKER,(unsigned)MQTT_PORT,clientId,Config::MQTT_QOS);
    publishGatewayStatus();
  }
  else {++mqttFailures;Serial.printf("[MQTT] falha err=%d rc=%d | broker=%s:%u\n",(int)mqtt.lastError(),(int)mqtt.returnCode(),MQTT_BROKER,(unsigned)MQTT_PORT);}
  return ok;
}

static void publishGatewayStatus(){
  if(!mqtt.connected())return;
  JsonDocument doc;
  doc["gateway_id"]=Config::GATEWAY_ID;doc["online"]=true;doc["lora_online"]=diagLoraOk.load();doc["ip"]=WiFi.localIP().toString();
  doc["timestamp_unix"]=unixNow();doc["timestamp_valid"]=unixNow()!=0;
  doc["noise_packets"]=rxNoise;doc["vibration_packets"]=rxVib;doc["crc_errors"]=crcErrors;doc["queue_drops"]=queueDrops;
  doc["firmware"]=Config::FIRMWARE_VERSION;doc["shift_id"]=currentShiftId();
  String j;serializeJson(doc,j);mqtt.publish(Config::TOPIC_GATEWAY_STATUS,j,true,Config::MQTT_QOS);
}

static void netTask(void*){
  GatewayItem item{};bool pending=false;uint32_t lastStatus=millis()-Config::STATUS_INTERVAL_MS;
  for(;;){
    diagNetBeatMs.store(millis(),std::memory_order_relaxed);
    if(WiFi.status()==WL_CONNECTED){ensureNtp();mqttConnect();if(mqtt.connected()){if(!mqtt.loop()){mqttOnline=false;}}}
    else mqttOnline=false;

    if(!pending&&xQueueReceive(q,&item,pdMS_TO_TICKS(100))==pdTRUE)pending=true;

    if(pending){
      const String topic=item.type==NgProto::PKT_NOISE?noiseTopic(item.noise.p.area_id):vibrationTopic(item.vib.p.machine_id);
      const String json=item.type==NgProto::PKT_NOISE?noiseJson(item):vibJson(item);
      if(!Config::MQTT_ENABLE){Serial.println(F("[MQTT] desabilitado; pacote removido da fila."));pending=false;}
      else if(mqttConnect()){
        if(mqtt.publish(topic,json,false,Config::MQTT_QOS)){
          ++mqttPublished;Serial.printf("[MQTT] OK QoS%u | %s | %u bytes\n",Config::MQTT_QOS,topic.c_str(),(unsigned)json.length());pending=false;
        }else{
          ++mqttFailures;mqttOnline=false;Serial.printf("[MQTT] falha publish err=%d; pacote permanece pendente.\n",(int)mqtt.lastError());mqtt.disconnect();delay(250);
        }
      }else delay(100);
    }

    if(millis()-lastStatus>=Config::STATUS_INTERVAL_MS){lastStatus=millis();if(mqtt.connected())publishGatewayStatus();}
  }
}

static void health(){
  JsonDocument doc;
  doc["ok"]=diagLoraOk.load();doc["lora_online"]=diagLoraOk.load();doc["lora_nss"]=diagActiveNss;doc["lora_spi_hz"]=diagActiveSpi;doc["role"]="lora_mqtt_gateway";doc["ip"]=WiFi.localIP().toString();doc["wifi_online"]=WiFi.status()==WL_CONNECTED;
  doc["lora_mhz"]=915;doc["firmware"]=Config::FIRMWARE_VERSION;doc["protocol_version"]=NgProto::VERSION;doc["shift_id"]=currentShiftId();doc["mqtt_online"]=(bool)mqttOnline;doc["mqtt_broker"]=MQTT_BROKER;doc["mqtt_qos"]=Config::MQTT_QOS;
  doc["timestamp_valid"]=unixNow()!=0;doc["noise_packets"]=rxNoise;doc["vibration_packets"]=rxVib;doc["mqtt_published"]=mqttPublished;doc["mqtt_failures"]=mqttFailures;doc["crc_errors"]=crcErrors;doc["queue_drops"]=queueDrops;
  String j;serializeJson(doc,j);server.send(200,"application/json",j);
}

static void receiveLoRa(){
  const int n=LoRa.parsePacket();if(n<=0)return;
  uint8_t buf[255]{};size_t got=0;
  while(LoRa.available()&&got<sizeof(buf))buf[got++]=(uint8_t)LoRa.read();
  while(LoRa.available())LoRa.read();
  const int rssi=LoRa.packetRssi();const float snr=LoRa.packetSnr();
  if(got<sizeof(NgProto::PacketHeader)){++crcErrors;return;}
  const auto*h=reinterpret_cast<const NgProto::PacketHeader*>(buf);
  if(h->magic!=NgProto::MAGIC||h->version!=NgProto::VERSION||h->destination!=Config::NODE_ID)return;
  if(h->source==0 || h->source==Config::NODE_ID){Serial.println(F("[LORA] source invalido; ignorado."));return;}

  GatewayItem item{};item.type=h->type;item.rssi=rssi;item.snr=snr;item.received_unix=unixNow();
  bool valid=false,duplicate=false,queued=false,shiftResync=false;

  if(h->type==NgProto::PKT_NOISE&&got==sizeof(NgProto::NoisePacket)){
    memcpy(&item.noise,buf,sizeof(item.noise));
    valid=NgProto::packetValid(item.noise) && NgProto::headerMatches(item.noise.h,NgProto::PKT_NOISE,sizeof(NgProto::NoisePayload));
    if(valid){
      duplicate=packetIsDuplicate(item.noise.h.source,item.noise.h.boot_id,item.noise.h.seq);
      const uint32_t gatewayShift=currentShiftId();
      shiftResync=!duplicate && gatewayShift!=0 && item.noise.p.shift_id!=gatewayShift;
      if(shiftResync){
        // Nao grava dose/LAeq do turno anterior. O ACK informa o novo shift e o no zera antes do proximo envio.
        Serial.printf("[SHIFT] node=%u fora de jornada: node=%lu gateway=%lu -> ressincronizando\n",
                      item.noise.h.source,(unsigned long)item.noise.p.shift_id,(unsigned long)gatewayShift);
      }else if(!duplicate){
        queued=xQueueSend(q,&item,0)==pdTRUE;
        if(queued){markPacketAccepted(item.noise.h.source,item.noise.h.boot_id,item.noise.h.seq);++rxNoise;printNoiseSummary(item);}
        else ++queueDrops;
      }
    }
  }else if(h->type==NgProto::PKT_VIBRATION&&got==sizeof(NgProto::VibrationPacket)){
    memcpy(&item.vib,buf,sizeof(item.vib));
    valid=NgProto::packetValid(item.vib) && NgProto::headerMatches(item.vib.h,NgProto::PKT_VIBRATION,sizeof(NgProto::VibrationPayload));
    if(valid){
      duplicate=packetIsDuplicate(item.vib.h.source,item.vib.h.boot_id,item.vib.h.seq);
      if(!duplicate){
        queued=xQueueSend(q,&item,0)==pdTRUE;
        if(queued){markPacketAccepted(item.vib.h.source,item.vib.h.boot_id,item.vib.h.seq);++rxVib;printVibSummary(item);}
        else ++queueDrops;
      }
    }
  }

  if(!valid){++crcErrors;Serial.println(F("[LORA] pacote invalido/tamanho/CRC."));return;}
    if (duplicate || queued || shiftResync) {
    ack(h->source, h->boot_id, h->seq, h->type, rssi, snr);
    piscarLed();
  }
  if(duplicate)Serial.printf("[LORA] duplicata node=%u boot=%s seq=%lu -> ACK repetido\n",h->source,bootIdHex(h->boot_id).c_str(),(unsigned long)h->seq);
  if(!duplicate&&!queued&&!shiftResync)Serial.printf("[LORA] DROP fila cheia node=%u seq=%lu\n",h->source,(unsigned long)h->seq);
}

void setup(){
  Serial.begin(115200);
    pinMode(LED_STATUS, OUTPUT);
  digitalWrite(LED_STATUS, LOW);

  esp_timer_create_args_t ledArgs{};
  ledArgs.callback = ledOff;
  ledArgs.name = "led_status";

  if (ledTimer == nullptr) {
    if (esp_timer_create(&ledArgs, &ledTimer) != ESP_OK) {
      ledTimer = nullptr;
      Serial.println("[LED] Falha no temporizador");
    }
  }
  Serial.println(F("\n[BOOT] setup() iniciado - NoiseGuard DIAG V2"));
  Serial.flush();
  // Janela curta para a IDE abrir o monitor; mensagens repetidas no boot.
  for(unsigned i=1;i<=3;++i){
    delay(500);
    Serial.printf("[BOOT] UART ativa %u/3 | baud=115200\n",i);
  }
  Serial.printf("[BOOT] reset_reason=%d | chip=%s | revisao=%u | flash=%lu bytes | CPU=%u MHz\n",
                (int)esp_reset_reason(),ESP.getChipModel(),(unsigned)ESP.getChipRevision(),
                (unsigned long)ESP.getFlashChipSize(),(unsigned)ESP.getCpuFreqMHz());
  diagStep("Gerando identificador de boot");
  gatewayBootId=generateBootId();
  Serial.println(F("=== GATEWAY V8.1: LoRa SX1276 -> MQTT QoS1 ==="));
  Serial.printf("Firmware=%s | Boot=%s\n",Config::FIRMWARE_VERSION,bootIdHex(gatewayBootId).c_str());
  Serial.printf("LoRa: SCK=%d MISO=%d MOSI=%d NSS=%d RST=%d DIO0=%d\n",Config::LORA_SCK,Config::LORA_MISO,Config::LORA_MOSI,Config::LORA_NSS,Config::LORA_RST,Config::LORA_DIO0);
  diagLoraOk=loraBegin(Config::LORA_NSS);
  if(!diagLoraOk.load())Serial.println(F("[DIAG V2] Modo degradado: radio offline, testando rede independentemente."));
  Serial.println(F("[DIAG V2] Serial: STATUS / RETRY; NSS5 apenas se GPIO5 confirmado seguro."));

  diagStep("WiFi: inicio");
  wifiConnect();
  diagStep("WiFi: etapa finalizada; preparando MQTT");
  mqtt.begin(MQTT_BROKER,MQTT_PORT,mqttNet);
  mqtt.setOptions(Config::MQTT_KEEPALIVE_SECONDS,true,Config::MQTT_TIMEOUT_MS);
  mqtt.setWill(Config::TOPIC_GATEWAY_STATUS,"{\"gateway_id\":\"GATEWAY_01\",\"online\":false}",true,Config::MQTT_QOS);

  diagStep("HTTP: iniciando servidor /health");
  server.on("/health",health);server.begin();
  diagStep("FreeRTOS: criando fila de 32 pacotes");
  q=xQueueCreate(32,sizeof(GatewayItem));
  if(!q)while(true){Serial.printf("[ERRO] fila gateway | heap=%lu bytes | UART ativa\n",(unsigned long)ESP.getFreeHeap());delay(2000);}
  diagStep("FreeRTOS: iniciando tarefa MQTT no core 0");
  diagNetTaskOk=xTaskCreatePinnedToCore(netTask,"mqtt",10240,nullptr,1,nullptr,0)==pdPASS;
  if(!diagNetTaskOk)Serial.println(F("[ERRO] tarefa MQTT nao criada; sem publicacao MQTT."));
  Serial.println(F("[HTTP] health: http://192.168.137.119/health"));
  Serial.printf("[MQTT] area: %s/XX/ruido | maquina: %s/XX/vibracao\n",Config::TOPIC_NOISE_PREFIX,Config::TOPIC_VIBRATION_PREFIX);
  diagStep("setup() concluido; entrando no loop()");
  diagStatus("BOOT CONCLUIDO");
}

void loop(){
  if(diagLoraOk.load())receiveLoRa();
  server.handleClient();
  diagSerialCommands();
  if(!diagLoraOk.load() && millis()-diagLastLoraAttempt>=DIAG_LORA_RETRY_MS){
    diagLoraOk=loraBegin(Config::LORA_NSS);
  }
  static uint32_t t=0;
  if(WiFi.status()!=WL_CONNECTED&&millis()-t>Config::WIFI_RETRY_MS){t=millis();WiFi.reconnect();}
  ensureNtp();
  static uint32_t lastDiag=millis();
  if(millis()-lastDiag>=DIAG_INTERVAL_MS){
    lastDiag=millis();
    diagStatus("HEARTBEAT");
  }
  delay(1);
}
