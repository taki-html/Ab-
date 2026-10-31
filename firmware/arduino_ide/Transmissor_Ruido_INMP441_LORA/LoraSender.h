#pragma once
#include <Arduino.h>
#include "LoraProtocol.h"

struct LoraAckInfo {
  int rssi_dbm=0;
  float snr_db=0.0f;
  uint32_t current_shift_id=0;
};

class LoraSender {
 public:
  bool begin();
  bool send(const NgProto::NoisePacket& packet, LoraAckInfo* ackInfo=nullptr);
 private:
  bool waitAck_(uint64_t bootId, uint32_t seq, LoraAckInfo& info);
};
