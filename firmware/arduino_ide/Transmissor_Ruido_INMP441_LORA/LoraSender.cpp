#include "LoraSender.h"
#include "Config.h"
#include <SPI.h>
#include <LoRa.h>


#include <esp_timer.h>

static constexpr int LED_STATUS = 13;
static constexpr uint64_t LED_PULSE_US = 500000;

static esp_timer_handle_t ledTimer = nullptr;

static_assert(
  LED_STATUS != Config::LORA_NSS &&
  LED_STATUS != Config::LORA_RST &&
  LED_STATUS != Config::LORA_SCK &&
  LED_STATUS != Config::LORA_MISO &&
  LED_STATUS != Config::LORA_MOSI &&
  LED_STATUS != Config::LORA_DIO0 &&
  LED_STATUS != Config::I2S_WS_PIN &&
  LED_STATUS != Config::I2S_SCK_PIN &&
  LED_STATUS != Config::I2S_SD_PIN &&
  LED_STATUS != Config::LCD_SDA &&
  LED_STATUS != Config::LCD_SCL,
  "Conflito de GPIO do LED"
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

bool LoraSender::begin() {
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
  pinMode(Config::LORA_NSS,OUTPUT); digitalWrite(Config::LORA_NSS,HIGH);
  pinMode(Config::LORA_RST,OUTPUT); digitalWrite(Config::LORA_RST,HIGH);
  SPI.begin(Config::LORA_SCK,Config::LORA_MISO,Config::LORA_MOSI,Config::LORA_NSS);
  LoRa.setPins(Config::LORA_NSS,Config::LORA_RST,Config::LORA_DIO0);
  LoRa.setSPIFrequency(4000000);
  if (!LoRa.begin(Config::LORA_FREQUENCY_HZ)) return false;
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

bool LoraSender::waitAck_(uint64_t bootId, uint32_t seq, LoraAckInfo& info) {
  const uint32_t start=millis();
  while (millis()-start<Config::ACK_TIMEOUT_MS) {
    const int n=LoRa.parsePacket();
    if (n==(int)sizeof(NgProto::AckPacket)) {
      NgProto::AckPacket a{}; uint8_t* p=(uint8_t*)&a;
      for (size_t i=0;i<sizeof(a)&&LoRa.available();++i) p[i]=(uint8_t)LoRa.read();
      if (NgProto::packetValid(a) &&
          NgProto::headerMatches(a.h,NgProto::PKT_ACK,sizeof(NgProto::AckPayload)) &&
          a.h.destination==Config::NODE_ID && a.h.source==Config::GATEWAY_NODE_ID &&
          a.p.acked_boot_id==bootId && a.p.acked_seq==seq && a.p.acked_type==NgProto::PKT_NOISE) {
        info.rssi_dbm=a.p.rssi_dbm;
        info.snr_db=float(a.p.snr_x10)/10.0f;
        info.current_shift_id=a.p.current_shift_id;
        return true;
      }
    } else if (n>0) {
      while (LoRa.available()) LoRa.read();
    }
    delay(2);
  }
  return false;
}

bool LoraSender::send(const NgProto::NoisePacket& pkt, LoraAckInfo* ackInfo) {
  for (uint8_t attempt=1;attempt<=Config::SEND_RETRIES;++attempt) {
    LoRa.idle();
    if (!LoRa.beginPacket()) { delay(50); continue; }
    LoRa.write((const uint8_t*)&pkt,sizeof(pkt));
    if (!LoRa.endPacket()) { delay(50); continue; }
    LoRa.receive();

    LoraAckInfo info{};
    if (waitAck_(pkt.h.boot_id,pkt.h.seq,info)) {
      piscarLed();
      if(ackInfo)*ackInfo=info;
      Serial.printf("[LORA] ACK seq=%lu tentativa=%u RSSI=%d SNR=%.1f shift=%lu\n",
                    (unsigned long)pkt.h.seq,attempt,info.rssi_dbm,info.snr_db,
                    (unsigned long)info.current_shift_id);
      return true;
    }
    delay(random(120,450));
  }
  Serial.printf("[LORA] SEM ACK seq=%lu\n",(unsigned long)pkt.h.seq);
  return false;
}
