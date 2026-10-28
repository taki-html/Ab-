#include "LoraSender.h"
#include "Config.h"
#include <SPI.h>
#include <LoRa.h>

bool LoraSender::begin() {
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

bool LoraSender::waitAck_(uint32_t seq, int& rssi, float& snr) {
  const uint32_t start=millis();
  while (millis()-start<Config::ACK_TIMEOUT_MS) {
    const int n=LoRa.parsePacket();
    if (n==(int)sizeof(NgProto::AckPacket)) {
      NgProto::AckPacket a{}; uint8_t* p=(uint8_t*)&a;
      for (size_t i=0;i<sizeof(a)&&LoRa.available();++i) p[i]=(uint8_t)LoRa.read();
      if (NgProto::packetValid(a) && a.h.type==NgProto::PKT_ACK &&
          a.h.destination==Config::NODE_ID && a.acked_seq==seq && a.acked_type==NgProto::PKT_NOISE) {
        rssi=a.rssi_dbm; snr=float(a.snr_x10)/10.0f; return true;
      }
    } else if (n>0) while (LoRa.available()) LoRa.read();
    delay(2);
  }
  return false;
}

bool LoraSender::send(const NgProto::NoisePacket& pkt) {
  for (uint8_t attempt=1;attempt<=Config::SEND_RETRIES;++attempt) {
    LoRa.idle();
    if (!LoRa.beginPacket()) { delay(50); continue; }
    LoRa.write((const uint8_t*)&pkt,sizeof(pkt));
    if (!LoRa.endPacket()) { delay(50); continue; }
    LoRa.receive();
    int rssi=0; float snr=0;
    if (waitAck_(pkt.h.seq,rssi,snr)) {
      Serial.printf("[LORA] ACK seq=%lu tentativa=%u RSSI=%d SNR=%.1f\n",
                    (unsigned long)pkt.h.seq,attempt,rssi,snr); return true;
    }
    delay(random(120,450));
  }
  Serial.printf("[LORA] SEM ACK seq=%lu\n",(unsigned long)pkt.h.seq);
  return false;
}
