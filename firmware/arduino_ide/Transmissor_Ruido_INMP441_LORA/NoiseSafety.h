#pragma once
#include <Arduino.h>
#include "Config.h"
#include "LoraProtocol.h"

struct NoiseSafetyState {
  float dba_slow=NAN;
  float laeq_shift=NAN;
  float dba_max=-200.0f;
  float dose_pct=0.0f;
  uint16_t max_exposure_minutes=0xFFFF;
  uint16_t remaining_minutes=0xFFFF;
  float required_nrrsf_db=0.0f;
  float configured_nrrsf_db=Config::PROTECTOR_NRR_SF_DB;
  float protected_dba=NAN;
  uint8_t limit_status=NgProto::NOISE_NOT_CALIBRATED;
  uint8_t protection_status=NgProto::PROT_NOT_REQUIRED_BY_85;
};

class NoiseSafety {
 public:
  void resetShift();
  void update(float dbaInstant, float dtSeconds);
  const NoiseSafetyState& state() const { return s_; }
  static uint16_t allowedMinutes(float dba);
 private:
  NoiseSafetyState s_{};
  bool slow_init_=false;
  double slow_power_=0.0;
  double leq_energy_seconds_=0.0;
  double leq_seconds_=0.0;
  double dose_fraction_=0.0;
};
