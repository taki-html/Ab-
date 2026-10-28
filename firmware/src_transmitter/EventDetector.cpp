#include "EventDetector.h"
#include "SeqPersistence.h"

#include <cstring>
#include <esp_random.h>
#include <time.h>

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copie secrets.example.h para secrets.h e configure Wi-Fi / receptor."
#endif

void EventDetector::begin() {
  phase_ = Phase::Idle;
  last_sample_ms_ = 0;
  debounce_above_count_ = 0;
  silence_below_count_ = 0;
  pinMode(KY037_AO_PIN, INPUT);
  if (KY037_DO_PIN >= 0) {
    pinMode(KY037_DO_PIN, INPUT);
  }
  analogSetPinAttenuation(KY037_AO_PIN, ADC_11db);
  analogReadResolution(12);
}

uint32_t EventDetector::readAdcSmoothed_() {
  // Duas leituras com pequeno espaçamento reduzem glitches de ADC em alguns layouts.
  uint32_t a = analogRead(KY037_AO_PIN);
  delayMicroseconds(120);
  uint32_t b = analogRead(KY037_AO_PIN);
  return (a + b) / 2;
}

bool EventDetector::readDigitalOptional_() {
  if (KY037_DO_PIN < 0) return false;
  return digitalRead(KY037_DO_PIN) == HIGH;
}

void EventDetector::resetAccumulators_() {
  adc_min_ = 4095;
  adc_max_ = 0;
  adc_sum_ = 0;
  sample_count_ = 0;
  digital_hit_ = false;
}

void EventDetector::generateUuid_(char* out, size_t out_sz, uint32_t seq) {
  uint64_t mac = ESP.getEfuseMac();
  uint32_t rnd = esp_random();
  snprintf(out, out_sz, "%s-%08llX-%u-%08lX", DEVICE_ID, static_cast<unsigned long long>(mac),
           static_cast<unsigned>(seq), static_cast<unsigned long>(rnd));
}

bool EventDetector::poll(SoundEventRecord* out_ready) {
  const uint32_t now_ms = millis();
  if (now_ms - last_sample_ms_ < SAMPLE_INTERVAL_MS) {
    return false;
  }
  last_sample_ms_ = now_ms;

  const uint32_t adc = readAdcSmoothed_();
  const bool dig = readDigitalOptional_();

  const bool loud_start = adc >= THRESHOLD_ADC_START;
  const bool quiet_end = adc < THRESHOLD_ADC_END;

  switch (phase_) {
    case Phase::Idle:
      if (loud_start) {
        debounce_above_count_++;
        if (debounce_above_count_ >= DEBOUNCE_START_SAMPLES) {
          phase_ = Phase::Active;
          time(&active_start_unix_);
          active_start_millis_ = millis();
          resetAccumulators_();
          silence_below_count_ = 0;
          debounce_above_count_ = 0;
          Serial.println(F("[EVT] Início de evento confirmado (debounce)."));
        }
      } else {
        debounce_above_count_ = 0;
      }
      break;

    case Phase::Active:
      if (dig) digital_hit_ = true;
      /*
       * Estatísticas só com amostras “com som” (>= THRESHOLD_ADC_END).
       * O período de silêncio que encerra o evento não entra na média/min/máx,
       * evitando puxar a média para baixo artificialmente.
       */
      if (adc >= THRESHOLD_ADC_END) {
        adc_min_ = min(adc_min_, adc);
        adc_max_ = max(adc_max_, adc);
        adc_sum_ += adc;
        sample_count_++;
      }

      if (quiet_end) {
        silence_below_count_++;
      } else {
        silence_below_count_ = 0;
      }

      {
        const uint32_t silence_ms = silence_below_count_ * SAMPLE_INTERVAL_MS;
        if (silence_ms >= SILENCE_DURATION_MS) {
          const uint32_t dur_ms = millis() - active_start_millis_;
          phase_ = Phase::Idle;
          debounce_above_count_ = 0;
          silence_below_count_ = 0;

          if (dur_ms < MIN_EVENT_DURATION_MS || sample_count_ == 0) {
            Serial.printf("[EVT] Evento descartado (curto demais: %u ms, amostras %u)\n", dur_ms,
                          static_cast<unsigned>(sample_count_));
            return false;
          }

          time_t unix_end = 0;
          time(&unix_end);

          const uint32_t s_seq = nextPersistentEventSeq();

          memset(out_ready, 0, sizeof(SoundEventRecord));
          generateUuid_(out_ready->event_uuid, sizeof(out_ready->event_uuid), s_seq);
          out_ready->event_seq = s_seq;
          out_ready->unix_start = active_start_unix_;
          out_ready->unix_end = unix_end;
          out_ready->duration_ms = dur_ms;
          out_ready->adc_min = adc_min_;
          out_ready->adc_max = adc_max_;
          out_ready->adc_sum = adc_sum_;
          out_ready->sample_count = sample_count_;
          out_ready->digital_hit = digital_hit_;

          Serial.printf("[EVT] Fim evento seq=%u dur=%u ms amostras=%u ADC min/max=%u/%u\n",
                        static_cast<unsigned>(s_seq), static_cast<unsigned>(dur_ms),
                        static_cast<unsigned>(sample_count_), static_cast<unsigned>(adc_min_),
                        static_cast<unsigned>(adc_max_));
          return true;
        }
      }
      break;
  }

  return false;
}
