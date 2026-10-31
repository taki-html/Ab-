#pragma once
#include <Arduino.h>
#include <Preferences.h>

// Reserva blocos de sequencias na NVS para evitar uma escrita de flash a cada pacote.
// Se a NVS falhar temporariamente, a sequencia continua monotonicamente em RAM;
// ao recuperar, o proximo bloco parte do maior valor entre RAM e NVS.
class PersistentSequence {
 public:
  bool begin(const char* ns, uint32_t blockSize = 256) {
    ns_ = ns;
    block_ = blockSize < 16 ? 16 : blockSize;
    current_ = 1;
    limit_ = 1;
    return reserveBlock_();
  }

  uint32_t next() {
    if (current_ >= limit_) {
      if (!reserveBlock_()) {
        // Nao volta para uma faixa antiga durante esta energizacao.
        if (current_ == 0 || current_ == 0xFFFFFFFFu) current_ = 1;
        return current_++;
      }
    }
    return current_++;
  }

 private:
  bool reserveBlock_() {
    Preferences p;
    if (!p.begin(ns_, false)) return false;
    uint32_t stored = p.getUInt("next", 1);
    if (stored == 0) stored = 1;

    uint32_t start = stored;
    // Se a execucao continuou em RAM apos uma falha de NVS, nao reserve para tras.
    if (current_ > start && current_ < 0xFFFFFFFFu) start = current_;
    if (start > (0xFFFFFFFFu - block_)) start = 1;

    const uint32_t newLimit = start + block_;
    const size_t written = p.putUInt("next", newLimit);
    p.end();
    if (written == 0) return false;

    current_ = start;
    limit_ = newLimit;
    return true;
  }

  const char* ns_ = "seq";
  uint32_t block_ = 256;
  uint32_t current_ = 1;
  uint32_t limit_ = 1;
};
