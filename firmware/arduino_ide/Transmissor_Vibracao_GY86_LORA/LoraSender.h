#pragma once
#include <Arduino.h>
#include "LoraProtocol.h"

class LoraSender {
 public:
  bool begin();
  bool send(const NgProto::VibrationPacket& p);
 private:
  bool ack_(uint64_t bootId,uint32_t seq,int&r,float&s);
};
