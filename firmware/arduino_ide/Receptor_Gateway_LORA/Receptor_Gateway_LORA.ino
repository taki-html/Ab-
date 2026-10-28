#include <Arduino.h>
#include <SPI.h>
#include <LoRa.h>
#include <WiFi.h>
#include <WebServer.h>
#include <PubSubClient.h>
#include <time.h>
#include "Config.h"
#include "LoraProtocol.h"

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
static PubSubClient mqtt(mqttNet);

static uint32_t rxNoise=0,rxVib=0,crcErrors=0,queueDrops=0,mqttPublished=0,mqttFailures=0;
static uint32_t lastSeqNoise=0,lastSeqVib=0;
static volatile bool mqttOnline=false;
static uint32_t lastMqttAttempt=0;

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

static bool wifiConnect(){
  WiFi.mode(WIFI_STA);WiFi.setSleep(false);
  IPAddress ip(Config::IP1,Config::IP2,Config::IP3,Config::IP4);
  IPAddress gw(Config::GW1,Config::GW2,Config::GW3,Config::GW4);
  IPAddress mask(255,255,255,0),dns(8,8,8,8);
  if(!WiFi.config(ip,gw,mask,dns))Serial.println(F("[WIFI] falha ao aplicar IP fixo."));
  WiFi.begin(WIFI_SSID,WIFI_PASS);
  const uint32_t t=millis();
  while(WiFi.status()!=WL_CONNECTED&&millis()-t<15000){delay(250);Serial.print('.');}
  Serial.println();
  if(WiFi.status()==WL_CONNECTED){
    Serial.printf("[WIFI] OK | SSID=%s | IP=%s | gateway=%s\n",WIFI_SSID,WiFi.localIP().toString().c_str(),WiFi.gatewayIP().toString().c_str());
    configTime(0,0,"pool.ntp.org","time.google.com");
    return true;
  }
  Serial.println(F("[WIFI] offline; recepcao LoRa continua."));
  return false;
}

static bool loraBegin(){
  pinMode(Config::LORA_NSS,OUTPUT);digitalWrite(Config::LORA_NSS,HIGH);
  pinMode(Config::LORA_RST,OUTPUT);digitalWrite(Config::LORA_RST,HIGH);
  SPI.begin(Config::LORA_SCK,Config::LORA_MISO,Config::LORA_MOSI,Config::LORA_NSS);
  LoRa.setPins(Config::LORA_NSS,Config::LORA_RST,Config::LORA_DIO0);
  LoRa.setSPIFrequency(4000000);
  if(!LoRa.begin(Config::LORA_FREQUENCY_HZ))return false;
  LoRa.setTxPower(Config::LORA_TX_POWER_DBM);
  LoRa.setSpreadingFactor(Config::LORA_SF);
  LoRa.setSignalBandwidth(Config::LORA_BW);
  LoRa.setCodingRate4(Config::LORA_CR_DENOM);
  LoRa.setPreambleLength(8);
  LoRa.setSyncWord(Config::LORA_SYNC_WORD);
  LoRa.enableCrc();LoRa.receive();
  return true;
}

static void ack(uint8_t dest,uint32_t seq,uint8_t type,int rssi,float snr){
  NgProto::AckPacket a{};
  a.h.magic=NgProto::MAGIC;a.h.version=NgProto::VERSION;a.h.type=NgProto::PKT_ACK;
  a.h.source=Config::NODE_ID;a.h.destination=dest;a.h.seq=seq;
  a.acked_seq=seq;a.acked_type=type;a.rssi_dbm=(int16_t)rssi;a.snr_x10=(int16_t)lroundf(snr*10);
  a.crc32=NgProto::packetCrc(a);
  LoRa.idle();
  if(LoRa.beginPacket()){LoRa.write((const uint8_t*)&a,sizeof(a));LoRa.endPacket();}
  LoRa.receive();
}

static String commonJsonPrefix(const GatewayItem&i,const char* sensorType,const char* deviceId){
  String j="{";
  j+="\"schema_version\":7";
  j+=",\"sensor_type\":\""+String(sensorType)+"\"";
  j+=",\"device_id\":\""+String(deviceId)+"\"";
  j+=",\"gateway_id\":\""+String(Config::GATEWAY_ID)+"\"";
  j+=",\"timestamp_unix\":"+String(i.received_unix);
  const String iso=isoUtc(i.received_unix);
  if(iso.length())j+=",\"timestamp_utc\":\""+iso+"\"";else j+=",\"timestamp_utc\":null";
  return j;
}

static String noiseJson(const GatewayItem&i){
  const auto&p=i.noise;const auto&d=p.p;
  String j=commonJsonPrefix(i,"NOISE","RUIDO_FABRICA_01");
  j+=",\"node_id\":"+String(p.h.source)+",\"area_id\":"+String(d.area_id)+",\"seq\":"+String(p.h.seq);
  j+=",\"spl_dba_slow\":"+String(d.dba_slow_x10/10.0f,1);
  j+=",\"laeq_dba\":"+String(d.laeq_shift_x10/10.0f,1);
  j+=",\"max_dba\":"+String(d.dba_max_x10/10.0f,1);
  j+=",\"dominant_frequency_hz\":"+String(d.dominant_hz_x10/10.0f,1);
  j+=",\"nr15_dose_pct\":"+String(d.dose_pct_x100/100.0f,2);
  if(d.max_exposure_minutes!=0xFFFF)j+=",\"max_exposure_minutes\":"+String(d.max_exposure_minutes);else j+=",\"max_exposure_minutes\":null";
  if(d.remaining_minutes!=0xFFFF)j+=",\"remaining_minutes\":"+String(d.remaining_minutes);else j+=",\"remaining_minutes\":null";
  j+=",\"required_attenuation_db\":"+String(d.required_nrrsf_x10/10.0f,1);
  j+=",\"protector_nrrsf_db\":"+String(d.configured_nrrsf_x10/10.0f,1);
  j+=",\"estimated_protected_dba\":"+String(d.protected_dba_x10/10.0f,1);
  j+=",\"exposure_status\":\""+String(NgProto::noiseStatusName(d.limit_status))+"\"";
  j+=",\"protector_status\":\""+String(NgProto::protectionStatusName(d.protection_status))+"\"";
  j+=",\"calibration_source\":\""+String(d.user_calibrated?"USER":"DATASHEET_APPROX")+"\"";
  for(uint8_t b=0;b<NgProto::NOISE_BANDS;++b)j+=",\"band"+String(b)+"_pct\":"+String(d.band_pct_x100[b]/100.0f,2);
  j+=",\"transport\":\"LORA_SX1276\",\"radio_rssi_dbm\":"+String(i.rssi)+",\"radio_snr_db\":"+String(i.snr,1)+"}";
  return j;
}

static String vibJson(const GatewayItem&i){
  const auto&p=i.vib;const auto&d=p.p;
  String j=commonJsonPrefix(i,"VIBRATION","VIBRACAO_MAQUINA_01");
  j+=",\"node_id\":"+String(p.h.source)+",\"machine_id\":"+String(d.machine_id)+",\"seq\":"+String(p.h.seq);
  j+=",\"rms_x_g\":"+String(d.rms_x_mg/1000.0f,4);
  j+=",\"rms_y_g\":"+String(d.rms_y_mg/1000.0f,4);
  j+=",\"rms_z_g\":"+String(d.rms_z_mg/1000.0f,4);
  j+=",\"rms_vector_g\":"+String(d.rms_vector_mg/1000.0f,4);
  j+=",\"rms_vector_m_s2\":"+String((d.rms_vector_mg/1000.0f)*9.80665f,4);
  j+=",\"peak_g\":"+String(d.peak_mg/1000.0f,4);
  j+=",\"velocity_rms_mm_s_est\":"+String(d.velocity_rms_mm_s_x100/100.0f,2);
  j+=",\"displacement_rms_um_est\":"+String(d.displacement_rms_um_x100/100.0f,2);
  j+=",\"dominant_frequency_hz\":"+String(d.dominant_hz_x100/100.0f,2);
  j+=",\"peak_2_frequency_hz\":"+String(d.peak2_hz_x100/100.0f,2);
  j+=",\"peak_3_frequency_hz\":"+String(d.peak3_hz_x100/100.0f,2);
  j+=",\"dominant_rpm_est\":"+String(d.dominant_rpm);
  j+=",\"crest_factor\":"+String(d.crest_factor_x100/100.0f,2);
  j+=",\"dominant_axis\":\""+String("XYZ"[d.dominant_axis%3])+"\"";
  j+=",\"condition_status\":\""+String(NgProto::vibrationStatusName(d.condition_status))+"\"";
  if(d.environment_valid){
    j+=",\"ambient_temperature_c\":"+String(d.ambient_temp_c_x100/100.0f,2);
    j+=",\"pressure_hpa\":"+String(d.pressure_pa/100.0f,2);
  }else j+=",\"ambient_temperature_c\":null,\"pressure_hpa\":null";
  for(uint8_t b=0;b<NgProto::VIB_BANDS;++b)j+=",\"band"+String(b)+"_pct\":"+String(d.band_pct_x100[b]/100.0f,2);
  j+=",\"transport\":\"LORA_SX1276\",\"radio_rssi_dbm\":"+String(i.rssi)+",\"radio_snr_db\":"+String(i.snr,1)+"}";
  return j;
}

static void printNoiseSummary(const GatewayItem&i){
  const auto&d=i.noise.p;
  Serial.println(F("\n========== RX RUIDO =========="));
  Serial.printf("Area      : %u | Node %u | Seq %lu\n",d.area_id,i.noise.h.source,(unsigned long)i.noise.h.seq);
  Serial.printf("Som       : %.1f dB(A) | LAeq %.1f | Max %.1f\n",d.dba_slow_x10/10.0f,d.laeq_shift_x10/10.0f,d.dba_max_x10/10.0f);
  Serial.printf("FFT       : %.1f Hz | Dose NR15 %.2f%%\n",d.dominant_hz_x10/10.0f,d.dose_pct_x100/100.0f);
  Serial.printf("Situacao  : %s | EPI %s\n",NgProto::noiseStatusName(d.limit_status),NgProto::protectionStatusName(d.protection_status));
  Serial.printf("LoRa      : RSSI %d dBm | SNR %.1f dB\n",i.rssi,i.snr);
  const String ts=isoUtc(i.received_unix);
  Serial.printf("Data UTC  : %s\n",ts.length()?ts.c_str():"NTP aguardando");
  Serial.println(F("=============================="));
}

static void printVibSummary(const GatewayItem&i){
  const auto&d=i.vib.p;
  Serial.println(F("\n======== RX VIBRACAO ========="));
  Serial.printf("Maquina   : %u | Node %u | Seq %lu\n",d.machine_id,i.vib.h.source,(unsigned long)i.vib.h.seq);
  Serial.printf("RMS       : %.4f g | %.3f m/s2\n",d.rms_vector_mg/1000.0f,(d.rms_vector_mg/1000.0f)*9.80665f);
  Serial.printf("Velocidade: %.2f mm/s | Deslocamento: %.2f um\n",d.velocity_rms_mm_s_x100/100.0f,d.displacement_rms_um_x100/100.0f);
  Serial.printf("FFT       : %.2f / %.2f / %.2f Hz | ~%lu rpm\n",d.dominant_hz_x100/100.0f,d.peak2_hz_x100/100.0f,d.peak3_hz_x100/100.0f,(unsigned long)d.dominant_rpm);
  Serial.printf("Condicao  : %s | eixo %c | crest %.2f\n",NgProto::vibrationStatusName(d.condition_status),"XYZ"[d.dominant_axis%3],d.crest_factor_x100/100.0f);
  if(d.environment_valid)Serial.printf("Ambiente  : %.2f C | %.2f hPa\n",d.ambient_temp_c_x100/100.0f,d.pressure_pa/100.0f);
  Serial.printf("LoRa      : RSSI %d dBm | SNR %.1f dB\n",i.rssi,i.snr);
  const String ts=isoUtc(i.received_unix);
  Serial.printf("Data UTC  : %s\n",ts.length()?ts.c_str():"NTP aguardando");
  Serial.println(F("=============================="));
}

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
  if(ok)Serial.printf("[MQTT] conectado em %s:%u | client=%s\n",MQTT_BROKER,(unsigned)MQTT_PORT,clientId);
  else {++mqttFailures;Serial.printf("[MQTT] falha rc=%d | broker=%s:%u\n",mqtt.state(),MQTT_BROKER,(unsigned)MQTT_PORT);}
  return ok;
}

static void publishGatewayStatus(){
  if(!mqtt.connected())return;
  String j="{\"gateway_id\":\""+String(Config::GATEWAY_ID)+"\",\"online\":true";
  j+=",\"ip\":\""+WiFi.localIP().toString()+"\"";
  j+=",\"noise_packets\":"+String(rxNoise)+",\"vibration_packets\":"+String(rxVib);
  j+=",\"crc_errors\":"+String(crcErrors)+",\"queue_drops\":"+String(queueDrops)+"}";
  mqtt.publish(Config::TOPIC_GATEWAY_STATUS,j.c_str(),true);
}

static void netTask(void*){
  GatewayItem item{};bool pending=false;uint32_t lastStatus=0;
  for(;;){
    if(WiFi.status()==WL_CONNECTED){mqttConnect();if(mqtt.connected())mqtt.loop();}
    else mqttOnline=false;

    if(!pending&&xQueueReceive(q,&item,pdMS_TO_TICKS(100))==pdTRUE)pending=true;

    if(pending){
      const char* topic=item.type==NgProto::PKT_NOISE?Config::TOPIC_NOISE:Config::TOPIC_VIBRATION;
      const String json=item.type==NgProto::PKT_NOISE?noiseJson(item):vibJson(item);
      if(!Config::MQTT_ENABLE){Serial.println(F("[MQTT] desabilitado; pacote removido da fila."));pending=false;}
      else if(mqttConnect()){
        if(mqtt.publish(topic,json.c_str(),false)){
          ++mqttPublished;
          Serial.printf("[MQTT] OK | %s | %u bytes\n",topic,(unsigned)json.length());
          pending=false;
        }else{
          ++mqttFailures;mqttOnline=false;Serial.println(F("[MQTT] falha ao publicar; mantendo pacote pendente."));mqtt.disconnect();delay(250);
        }
      }else delay(100);
    }

    if(millis()-lastStatus>=Config::STATUS_INTERVAL_MS){lastStatus=millis();if(mqtt.connected())publishGatewayStatus();}
  }
}

static void health(){
  String j="{\"ok\":true,\"role\":\"lora_mqtt_gateway\",\"ip\":\""+WiFi.localIP().toString()+"\"";
  j+=",\"lora_mhz\":915,\"protocol_version\":"+String(NgProto::VERSION);
  j+=",\"mqtt_online\":"+String(mqttOnline?"true":"false")+",\"mqtt_broker\":\""+String(MQTT_BROKER)+"\"";
  j+=",\"noise_packets\":"+String(rxNoise)+",\"vibration_packets\":"+String(rxVib);
  j+=",\"mqtt_published\":"+String(mqttPublished)+",\"mqtt_failures\":"+String(mqttFailures);
  j+=",\"crc_errors\":"+String(crcErrors)+",\"queue_drops\":"+String(queueDrops)+"}";
  server.send(200,"application/json",j);
}

static void receiveLoRa(){
  const int n=LoRa.parsePacket();if(n<=0)return;
  uint8_t buf[160]{};size_t got=0;
  while(LoRa.available()&&got<sizeof(buf))buf[got++]=(uint8_t)LoRa.read();
  while(LoRa.available())LoRa.read();
  const int rssi=LoRa.packetRssi();const float snr=LoRa.packetSnr();
  if(got<sizeof(NgProto::PacketHeader)){++crcErrors;return;}
  const auto*h=reinterpret_cast<const NgProto::PacketHeader*>(buf);
  if(h->magic!=NgProto::MAGIC||h->version!=NgProto::VERSION||h->destination!=Config::NODE_ID)return;

  GatewayItem item{};item.type=h->type;item.rssi=rssi;item.snr=snr;item.received_unix=unixNow();
  bool valid=false,duplicate=false,queued=false;
  if(h->type==NgProto::PKT_NOISE&&got==sizeof(NgProto::NoisePacket)){
    memcpy(&item.noise,buf,sizeof(item.noise));valid=NgProto::packetValid(item.noise);
    duplicate=valid&&item.noise.h.seq==lastSeqNoise;
    if(valid&&!duplicate){queued=xQueueSend(q,&item,0)==pdTRUE;if(queued){lastSeqNoise=item.noise.h.seq;++rxNoise;printNoiseSummary(item);}else ++queueDrops;}
  }else if(h->type==NgProto::PKT_VIBRATION&&got==sizeof(NgProto::VibrationPacket)){
    memcpy(&item.vib,buf,sizeof(item.vib));valid=NgProto::packetValid(item.vib);
    duplicate=valid&&item.vib.h.seq==lastSeqVib;
    if(valid&&!duplicate){queued=xQueueSend(q,&item,0)==pdTRUE;if(queued){lastSeqVib=item.vib.h.seq;++rxVib;printVibSummary(item);}else ++queueDrops;}
  }

  if(!valid){++crcErrors;Serial.println(F("[LORA] pacote invalido/CRC."));return;}
  if(duplicate||queued)ack(h->source,h->seq,h->type,rssi,snr);
  if(duplicate)Serial.printf("[LORA] duplicata node=%u seq=%lu -> ACK repetido\n",h->source,(unsigned long)h->seq);
  if(!duplicate&&!queued)Serial.printf("[LORA] DROP fila cheia node=%u seq=%lu\n",h->source,(unsigned long)h->seq);
}

void setup(){
  Serial.begin(115200);delay(250);
  Serial.println(F("=== GATEWAY V7: LoRa SX1276 -> MQTT ==="));
  Serial.printf("LoRa: SCK=%d MISO=%d MOSI=%d NSS=%d RST=%d DIO0=%d\n",Config::LORA_SCK,Config::LORA_MISO,Config::LORA_MOSI,Config::LORA_NSS,Config::LORA_RST,Config::LORA_DIO0);
  if(!loraBegin())while(true){Serial.println(F("[ERRO] SX1276 - confira 3V3/GND/NSS13/RST14/DIO0=27/antena"));delay(2000);}
  Serial.printf("[LORA] 915 MHz OK | protocolo V%u\n",NgProto::VERSION);

  wifiConnect();
  mqtt.setServer(MQTT_BROKER,MQTT_PORT);
  mqtt.setBufferSize(Config::MQTT_BUFFER_SIZE);
  mqtt.setKeepAlive(Config::MQTT_KEEPALIVE_SECONDS);

  server.on("/health",health);server.begin();
  q=xQueueCreate(32,sizeof(GatewayItem));
  if(!q)while(true){Serial.println(F("[ERRO] fila gateway"));delay(2000);}
  xTaskCreatePinnedToCore(netTask,"mqtt",8192,nullptr,1,nullptr,0);
  Serial.println(F("[HTTP] health: http://192.168.137.119/health"));
  Serial.printf("[MQTT] noise=%s | vibration=%s\n",Config::TOPIC_NOISE,Config::TOPIC_VIBRATION);
}

void loop(){
  receiveLoRa();server.handleClient();
  static uint32_t t=0;
  if(WiFi.status()!=WL_CONNECTED&&millis()-t>Config::WIFI_RETRY_MS){t=millis();WiFi.reconnect();}
  delay(1);
}
