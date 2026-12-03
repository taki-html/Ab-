#include "DbACalibration.h"
#include <Preferences.h>
#include <cmath>

void DbACalibration::begin() {
  Preferences p;
  if (p.begin("noise_cal", true)) {
    calibrated_=p.getBool("valid", false);
    if (calibrated_) {
      slope_=p.getFloat("slope",20.0f);
      offset_=p.getFloat("offset",Config::DATASHEET_DB_RMS_OFFSET);
    }
    p.end();
  }
}

float DbACalibration::convert(float m) const {
  if (!(m > 0.0f) || !std::isfinite(m)) return NAN;
  return slope_ * log10f(m) + offset_;
}

void DbACalibration::setPoint(uint8_t i, float m, float db) {
  if (!(m>0.0f) || !std::isfinite(m) || !std::isfinite(db)) {
    Serial.println(F("[CAL] Medida invalida.")); return;
  }
  if (i==1) {p1_metric_=m;p1_db_=db;p1_ok_=true;}
  else {p2_metric_=m;p2_db_=db;p2_ok_=true;}
  Serial.printf("[CAL] P%u metric=%.8f -> %.1f dB(A)\n", i, m, db);
}

bool DbACalibration::calculateAndSave() {
  if (!p1_ok_ || !p2_ok_ || p1_metric_==p2_metric_) {
    Serial.println(F("[CAL] Defina P1 e P2 diferentes.")); return false;
  }
  const float x1=log10f(p1_metric_), x2=log10f(p2_metric_);
  const float den=x2-x1;
  if (fabsf(den)<1e-6f) return false;
  const float s=(p2_db_-p1_db_)/den;
  const float b=p1_db_-s*x1;
  if (!std::isfinite(s)||!std::isfinite(b)||s<5.0f||s>40.0f) {
    Serial.printf("[CAL] Coeficientes suspeitos slope=%.3f offset=%.3f. Nao salvo.\n",s,b); return false;
  }
  
Preferences p;

if (!p.begin("noise_cal", false)) {
    Serial.println(F("[CAL] Erro ao abrir NVS."));
    return false;
}

const bool saved =
    p.putBool("valid", false) == 1 &&
    p.putFloat("slope", s) == sizeof(float) &&
    p.putFloat("offset", b) == sizeof(float) &&
    p.putBool("valid", true) == 1;

p.end();

if (!saved) {
    Serial.println(F("[CAL] Erro ao salvar calibracao."));
    return false;
}

slope_ = s;
offset_ = b;
calibrated_ = true;

Serial.println(F("[CAL] Calibracao salva com sucesso."));
printStatus();

return true;

}

void DbACalibration::reset() {
  Preferences p; if (p.begin("noise_cal",false)){p.clear();p.end();}
  calibrated_=false; p1_ok_=p2_ok_=false; slope_=20.0f; offset_=Config::DATASHEET_DB_RMS_OFFSET;
  Serial.println(F("[CAL] Reset. Usando estimativa provisoria do datasheet."));
}

void DbACalibration::printStatus() const {
  Serial.printf("[CAL] fonte=%s | dBA=%.4f*log10(A_RMS_FS)+%.4f\n",
                calibrated_?"USUARIO":"DATASHEET_APROX",slope_,offset_);
}
