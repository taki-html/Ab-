#pragma once
#include <Arduino.h>
#include "Config.h"
#include "LoraProtocol.h"
#include "VibrationAnalyzer.h"

class VibrationProfile {
 public:
  void begin();
  void startLearning();
  void observe(const VibrationFrame& f);
  bool saveLearning();
  void reset();
  void print() const;
  bool isLearning()const{return learning_;}
  uint8_t evaluate(const VibrationFrame& f) const;
 private:
  struct Baseline {
    uint32_t magic;
    float velMean,velStd;
    float dispMean,dispStd;
    float hzMean,hzStd;
    float bands[NgProto::VIB_BANDS];
  } b_{};
  bool available_=false,learning_=false;
  uint32_t n_=0;
  double velSum_=0,velSq_=0,dispSum_=0,dispSq_=0,hzSum_=0,hzSq_=0;
  double bandSum_[NgProto::VIB_BANDS]{};
};
