/**
 * Registro consolidado de um evento sonoro (pós-processamento no transmissor).
 */
#pragma once

#include <stdint.h>
#include <time.h>

struct SoundEventRecord {
  char event_uuid[96];
  uint32_t event_seq;
  time_t unix_start;
  time_t unix_end;
  uint32_t duration_ms;
  /** Mínimo/máximo/média aritmética sobre TODAS as amostras ADC do evento. */
  uint32_t adc_min;
  uint32_t adc_max;
  uint64_t adc_sum;
  uint32_t sample_count;
  /** true se pino digital DO indicou presença em algum momento (apoio). */
  bool digital_hit;
};
