#include "NoiseSafety.h"
#include <cmath>

namespace {
struct LimitRow { float db; uint16_t minutes; };
constexpr LimitRow TABLE[] = {
 {85,480},{86,420},{87,360},{88,300},{89,270},{90,240},{91,210},{92,180},
 {93,160},{94,135},{95,120},{96,105},{98,75},{100,60},{102,45},{104,35},
 {105,30},{106,25},{108,20},{110,15},{112,10},{114,8},{115,7}
};
}

uint16_t NoiseSafety::allowedMinutes(float dba) {
  if (!std::isfinite(dba) || dba < 85.0f) return 0xFFFF;
  if (dba > 115.0f) return 0;
  for (const auto& r : TABLE) if (dba <= r.db + 1e-4f) return r.minutes;
  return 0;
}

void NoiseSafety::resetShift() {
  s_=NoiseSafetyState{};
  slow_init_=false; slow_power_=0; leq_energy_seconds_=0; leq_seconds_=0; dose_fraction_=0;
  Serial.println(F("[SHIFT] Dose e LAeq reiniciados."));
}

void NoiseSafety::update(float dba, float dt) {
  if (!std::isfinite(dba) || dt<=0.0f) { s_.limit_status=NgProto::NOISE_NOT_CALIBRATED; return; }
  const double p=pow(10.0,double(dba)/10.0);
  const double alpha=exp(-double(dt)/double(Config::SLOW_TAU_SECONDS));
  if (!slow_init_) { slow_power_=p; slow_init_=true; }
  else slow_power_=alpha*slow_power_+(1.0-alpha)*p;
  s_.dba_slow=float(10.0*log10(slow_power_));

  leq_energy_seconds_ += p*double(dt);
  leq_seconds_ += double(dt);
  s_.laeq_shift=float(10.0*log10(leq_energy_seconds_/leq_seconds_));
  if (s_.dba_slow > s_.dba_max) s_.dba_max=s_.dba_slow;

  const uint16_t allowed=allowedMinutes(s_.dba_slow);
  s_.max_exposure_minutes=allowed;
  if (allowed==0) {
    s_.limit_status=NgProto::NOISE_CRITICAL_115;
  } else if (allowed!=0xFFFF) {
    dose_fraction_ += (double(dt)/60.0) / double(allowed);
  }
  s_.dose_pct=float(dose_fraction_*100.0);

  if (allowed==0) s_.remaining_minutes=0;
  else if (allowed==0xFFFF) s_.remaining_minutes=0xFFFF;
  else {
    const double remaining=(1.0-dose_fraction_)*double(allowed);
    s_.remaining_minutes=uint16_t(remaining>65534?65534:(remaining>0?remaining:0));
  }

  if (s_.dba_slow>115.0f) s_.limit_status=NgProto::NOISE_CRITICAL_115;
  else if (dose_fraction_>=1.0) s_.limit_status=NgProto::NOISE_DOSE_EXCEEDED;
  else if (s_.dba_slow>=85.0f || dose_fraction_>=0.5) s_.limit_status=NgProto::NOISE_ATTENTION;
  else s_.limit_status=NgProto::NOISE_OK;

  s_.required_nrrsf_db=fmaxf(0.0f,s_.dba_slow-Config::PROTECTED_TARGET_DBA);
  s_.configured_nrrsf_db=Config::PROTECTOR_NRR_SF_DB;
  s_.protected_dba=s_.dba_slow-Config::PROTECTOR_NRR_SF_DB;

  if (s_.dba_slow>115.0f && Config::PROTECTOR_NRR_SF_DB<=0.0f) s_.protection_status=NgProto::PROT_CRITICAL;
  else if (s_.required_nrrsf_db<=0.0f) s_.protection_status=NgProto::PROT_NOT_REQUIRED_BY_85;
  else if (Config::PROTECTOR_NRR_SF_DB<=0.0f) s_.protection_status=NgProto::PROT_SELECT_EPI;
  else if (s_.protected_dba<=Config::PROTECTED_TARGET_DBA) s_.protection_status=NgProto::PROT_CONFIGURED_OK;
  else s_.protection_status=NgProto::PROT_CONFIGURED_INSUFFICIENT;
}
