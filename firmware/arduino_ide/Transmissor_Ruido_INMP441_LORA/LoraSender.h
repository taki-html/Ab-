#pragma once
#include <Arduino.h>
#include "LoraProtocol.h"

class LoraSender {
 public:
  bool begin();
  bool send(const NgProto::NoisePacket& packet);
 private:
  bool waitAck_(uint32_t seq, int& rssi, float& snr);
};
