/**
 * Máquina de estados: detecta início/fim de evento com debounce e silêncio configurável.
 */
#pragma once

#include "EventTypes.h"
#include "config.h"
#include <Arduino.h>

class EventDetector {
 public:
  void begin();
  /**
   * Chamar no loop. Retorna true quando um evento acaba de ser fechado e está pronto.
   */
  bool poll(SoundEventRecord* out_ready);

 private:
  enum class Phase : uint8_t { Idle, Active };

  Phase phase_{Phase::Idle};
  uint32_t last_sample_ms_{0};
  uint16_t debounce_above_count_{0};
  uint16_t silence_below_count_{0};

  time_t active_start_unix_{0};
  uint32_t active_start_millis_{0};
  uint32_t adc_min_{4095};
  uint32_t adc_max_{0};
  uint64_t adc_sum_{0};
  uint32_t sample_count_{0};
  bool digital_hit_{false};

  uint32_t readAdcSmoothed_();
  bool readDigitalOptional_();
  void resetAccumulators_();
  void generateUuid_(char* out, size_t out_sz, uint32_t seq);
};
