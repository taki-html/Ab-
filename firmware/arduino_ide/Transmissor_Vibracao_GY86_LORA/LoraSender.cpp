#include "LoraSender.h"
#include "Config.h"
#include <SPI.h>
#include <LoRa.h>
#include <esp_timer.h>

static constexpr int LED_STATUS = 13;
static constexpr uint64_t LED_PULSE_US = 500000;

static esp_timer_handle_t ledTimer = nullptr;

static_assert(LED_STATUS != Config::LORA_NSS,
              "Conflito entre LED e LoRa NSS");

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

bool LoraSender::begin(){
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
  LoRa.enableCrc();
  Serial.println(F("[LORA] SX1276 OK 915 MHz."));
  return true;
}

bool LoraSender::ack_(uint64_t bootId,uint32_t seq,int&r,float&s){
  uint32_t st=millis();
  while(millis()-st<Config::ACK_TIMEOUT_MS){
    int n=LoRa.parsePacket();
    if(n==(int)sizeof(NgProto::AckPacket)){
      NgProto::AckPacket a{};uint8_t*p=(uint8_t*)&a;
      for(size_t i=0;i<sizeof(a)&&LoRa.available();++i)p[i]=LoRa.read();
      if(NgProto::packetValid(a) && NgProto::headerMatches(a.h,NgProto::PKT_ACK,sizeof(NgProto::AckPayload)) &&
         a.h.destination==Config::NODE_ID && a.h.source==Config::GATEWAY_NODE_ID &&
         a.p.acked_boot_id==bootId && a.p.acked_seq==seq && a.p.acked_type==NgProto::PKT_VIBRATION){
        r=a.p.rssi_dbm;s=a.p.snr_x10/10.0f;return true;
      }
    }else if(n>0)while(LoRa.available())LoRa.read();
    delay(2);
  }
  return false;
}

bool LoraSender::send(const NgProto::VibrationPacket&p){
  for(uint8_t a=1;a<=Config::SEND_RETRIES;++a){
    LoRa.idle();
    if(!LoRa.beginPacket()){delay(50);continue;}
    LoRa.write((const uint8_t*)&p,sizeof(p));
    if(!LoRa.endPacket()){delay(50);continue;}
    LoRa.receive();
    int r=0;float s=0;
    if(ack_(p.h.boot_id,p.h.seq,r,s)){
      piscarLed();
      Serial.printf("[LORA] ACK seq=%lu tentativa=%u RSSI=%d SNR=%.1f\n",(unsigned long)p.h.seq,a,r,s);
      return true;
    }
    delay(random(160,520));
  }
  Serial.printf("[LORA] SEM ACK seq=%lu\n",(unsigned long)p.h.seq);
  return false;
}
