#pragma once
#include <Arduino.h>
#include <Preferences.h>

// Reserva blocos de sequencias na NVS para evitar uma escrita de flash a cada pacote.
// Em caso de queda de energia, alguns numeros podem ser pulados, mas nao sao reutilizados.
class PersistentSequence {
 public:
  bool begin(const char* ns, uint32_t blockSize = 256) {
    ns_ = ns;
    block_ = blockSize < 16 ? 16 : blockSize;
    return reserveBlock_();
  }

  uint32_t next() {
    if (current_ >= limit_) {
      if (!reserveBlock_()) return ++fallback_;
    }
    return current_++;
  }

 private:
  bool reserveBlock_() {
    Preferences p;
    if (!p.begin(ns_, false)) return false;
    uint32_t start = p.getUInt("next", 1);
    if (start == 0 || start > 0xFFFFFF00u) start = 1;
    uint32_t newLimit = start + block_;
    p.putUInt("next", newLimit);
    p.end();
    current_ = start;
    limit_ = newLimit;
    fallback_ = newLimit;
    return true;
  }

  const char* ns_ = "seq";
  uint32_t block_ = 256;
  uint32_t current_ = 1;
  uint32_t limit_ = 1;
  uint32_t fallback_ = 1;
};
