#pragma once
#include <Arduino.h>
#include "Config.h"

class DbACalibration {
 public:
  void begin();
  float convert(float aWeightedRmsFs) const;
  void setPoint(uint8_t index, float metric, float referenceDbA);
  bool calculateAndSave();
  void reset();
  void printStatus() const;
  bool userCalibrated() const { return calibrated_; }
 private:
  bool calibrated_=false;
  bool p1_ok_=false, p2_ok_=false;
  float p1_metric_=0, p2_metric_=0, p1_db_=0, p2_db_=0;
  float slope_=20.0f;
  float offset_=Config::DATASHEET_DB_RMS_OFFSET;
};
