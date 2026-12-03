#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <cstdlib>
#include <cmath>
#include <stddef.h>
#include "Config.h"
#include "SoundSensor.h"
#include "NoiseSpectrum.h"
#include "DbACalibration.h"
#include "NoiseSafety.h"
#include "LoraSender.h"
#include "LoraProtocol.h"
#include "DisplayManager.h"
#include "PersistentSequence.h"
#include "Crc32.h"

static SoundSensor sensor;
static NoiseSpectrum spectrum;
static DbACalibration calibration;
static NoiseSafety safety;
static LoraSender radio;
static DisplayManager display;
static QueueHandle_t txQueue=nullptr;
static float currentMetric=0.0f;
static NoiseSpectrumFrame currentSpectrum{};
static uint32_t nextReportAt=0;
static PersistentSequence sequence;
static String serialLine;
static float calMetricPower[Config::CAL_AVG_WINDOWS]{};
static uint8_t calMetricCount=0, calMetricPos=0;
static double calMetricPowerSum=0.0;

static uint64_t bootId=0;
static uint32_t currentShiftId=0;
static volatile uint32_t pendingShiftId=0;
static portMUX_TYPE shiftMux=portMUX_INITIALIZER_UNLOCKED;
static Preferences shiftPrefs;
static uint32_t lastCheckpointAt=0;

static constexpr uint32_t SHIFT_STORE_MAGIC=0x53484631u; // SHF1
static constexpr uint16_t SHIFT_STORE_VERSION=1;

struct StoredShiftState {
  uint32_t magic=SHIFT_STORE_MAGIC;
  uint16_t version=SHIFT_STORE_VERSION;
  uint16_t size=0;
  uint32_t shift_id=0;
  NoiseSafetyCheckpoint safety{};
  uint32_t crc32=0;
};

static uint64_t generateBootId(){
  uint64_t id=(uint64_t(esp_random())<<32)|uint64_t(esp_random());
  return id ? id : 1;
}

static void printBootId(uint64_t id){
  Serial.printf("%08lX%08lX",(unsigned long)(id>>32),(unsigned long)(id&0xFFFFFFFFu));
}

static uint32_t storedShiftCrc(const StoredShiftState& st){
  return ngCrc32(reinterpret_cast<const uint8_t*>(&st),offsetof(StoredShiftState,crc32));
}

static void saveShiftCheckpoint(){
  if(currentShiftId==0)return; // ainda sem horario confirmado pelo gateway
  StoredShiftState st{};
  st.size=sizeof(StoredShiftState);
  st.shift_id=currentShiftId;
  st.safety=safety.checkpoint();
  st.crc32=storedShiftCrc(st);
  const size_t written=shiftPrefs.putBytes("state",&st,sizeof(st));
  if(written==sizeof(st)){
    lastCheckpointAt=millis();
    Serial.printf("[SHIFT] checkpoint salvo | shift=%lu | dose=%.2f%% | LAeq=%.1f\n",
                  (unsigned long)currentShiftId,safety.state().dose_pct,safety.state().laeq_shift);
  }else{
    Serial.println(F("[SHIFT] falha ao salvar checkpoint."));
  }
}

static bool loadShiftCheckpoint(){
  if(shiftPrefs.getBytesLength("state")!=sizeof(StoredShiftState))return false;
  StoredShiftState st{};
  if(shiftPrefs.getBytes("state",&st,sizeof(st))!=sizeof(st))return false;
  if(st.magic!=SHIFT_STORE_MAGIC || st.version!=SHIFT_STORE_VERSION || st.size!=sizeof(StoredShiftState))return false;
  if(st.crc32!=storedShiftCrc(st))return false;
  if(st.shift_id==0 || !safety.restoreCheckpoint(st.safety))return false;
  currentShiftId=st.shift_id;
  Serial.printf("[SHIFT] checkpoint restaurado | shift=%lu | dose=%.2f%% | LAeq=%.1f\n",
                (unsigned long)currentShiftId,safety.state().dose_pct,safety.state().laeq_shift);
  return true;
}

static void queueShiftFromAck(uint32_t shiftId){
  if(shiftId==0)return;
  portENTER_CRITICAL(&shiftMux);
  pendingShiftId=shiftId;
  portEXIT_CRITICAL(&shiftMux);
}


static void applyPendingShift() {
    uint32_t shiftId = 0;

    portENTER_CRITICAL(&shiftMux);
    shiftId = pendingShiftId;
    pendingShiftId = 0;
    portEXIT_CRITICAL(&shiftMux);

    if (shiftId == 0 || shiftId == currentShiftId)
        return;

    if (currentShiftId == 0) {
        currentShiftId = shiftId;

        Serial.printf(
            "[SHIFT] Primeira jornada confirmada: %lu\n",
            (unsigned long)currentShiftId
        );

        saveShiftCheckpoint();
        return;
    }

    Serial.printf(
        "[SHIFT] Mudanca detectada: %lu -> %lu\n",
        (unsigned long)currentShiftId,
        (unsigned long)shiftId
    );

    currentShiftId = shiftId;
    safety.resetShift();
    saveShiftCheckpoint();
}


static void updateCalibrationMetric(float rms){
  if(!(rms>0.0f)||!std::isfinite(rms))return;
  const float p=rms*rms;
  if(calMetricCount<Config::CAL_AVG_WINDOWS){
    calMetricPower[calMetricPos]=p; calMetricPowerSum+=p; ++calMetricCount;
  }else{
    calMetricPowerSum-=calMetricPower[calMetricPos];
    calMetricPower[calMetricPos]=p; calMetricPowerSum+=p;
  }
  calMetricPos=(calMetricPos+1)%Config::CAL_AVG_WINDOWS;
}

static float stableCalibrationMetric(){
  if(!calMetricCount)return currentMetric;
  return sqrtf(float(calMetricPowerSum/double(calMetricCount)));
}

static int16_t s10(float v){ if(!std::isfinite(v))return 0; return (int16_t)lroundf(v*10.0f); }
static uint16_t u100(float v){ if(!std::isfinite(v)||v<=0)return 0; float x=v*100.0f; return (uint16_t)(x>65535?65535:lroundf(x)); }

static NgProto::NoisePacket makePacket() {
  NgProto::NoisePacket pkt{};
  pkt.h.magic=NgProto::MAGIC;
  pkt.h.version=NgProto::VERSION;
  pkt.h.type=NgProto::PKT_NOISE;
  pkt.h.source=Config::NODE_ID;
  pkt.h.destination=Config::GATEWAY_NODE_ID;
  pkt.h.payload_size=sizeof(NgProto::NoisePayload);
  pkt.h.boot_id=bootId;
  pkt.h.seq=sequence.next();
  const auto& s=safety.state();
  pkt.p.shift_id=currentShiftId;
  pkt.p.dba_slow_x10=s10(s.dba_slow);
  pkt.p.laeq_shift_x10=s10(s.laeq_shift);
  pkt.p.dba_max_x10=s10(s.dba_max);
  pkt.p.dominant_hz_x10=(uint32_t)lroundf(fmaxf(0,currentSpectrum.dominant_hz)*10.0f);
  pkt.p.dose_pct_x100=(uint32_t)lroundf(fmaxf(0,s.dose_pct)*100.0f);
  pkt.p.max_exposure_minutes=s.max_exposure_minutes;
  pkt.p.remaining_minutes=s.remaining_minutes;
  pkt.p.required_nrrsf_x10=s10(s.required_nrrsf_db);
  pkt.p.configured_nrrsf_x10=s10(s.configured_nrrsf_db);
  pkt.p.protected_dba_x10=s10(s.protected_dba);
  pkt.p.limit_status=s.limit_status;
  pkt.p.protection_status=s.protection_status;
  pkt.p.user_calibrated=calibration.userCalibrated()?1:0;
  pkt.p.area_id=Config::AREA_ID;
  for(uint8_t i=0;i<NgProto::NOISE_BANDS;++i) pkt.p.band_pct_x100[i]=u100(currentSpectrum.band_percent[i]);
  pkt.crc32=NgProto::packetCrc(pkt);
  return pkt;
}

static void radioTask(void*) {
  NgProto::NoisePacket pkt{};
  for(;;){
    if(xQueueReceive(txQueue,&pkt,portMAX_DELAY)==pdTRUE){
      LoraAckInfo ack{};
      
if (radio.send(pkt, &ack)) {
    queueShiftFromAck(ack.current_shift_id);

    Serial.printf(
        "[LORA] ACK recebido | Jornada=%lu\n",
        (unsigned long)ack.current_shift_id
    );
} else {
    Serial.println(
        F("[LORA] Falha no envio ou ACK nao recebido")
    );
}

    }
  }
}

static void printHelp(){
  Serial.println(F("\nCOMANDOS:"));
  Serial.println(F("CAL P1 70.0 | CAL P2 90.0 | CAL SAVE | CAL SHOW | CAL RESET"));
  Serial.println(F("SHIFT SHOW   -> mostra a jornada confirmada pelo gateway"));
  Serial.println(F("SHIFT RESET  -> zera manualmente LAeq/dose da jornada atual"));
  Serial.println(F("EPI SHOW     -> mostra NRRsf configurado"));
  Serial.println(F("HELP\n"));
}

static void handleCommand(String c){
  c.trim(); String u=c; u.toUpperCase();
  
if (u.startsWith("CAL P1 ") ||
    u.startsWith("CAL P2 ")) {

    const uint8_t point =
        u.startsWith("CAL P1 ") ? 1 : 2;

    String value = u.substring(7);
    value.trim();

    const char* start = value.c_str();
    char* end = nullptr;

    const float referenceDb = std::strtof(start, &end);

    if (end == start || *end != '\0' ||
        !std::isfinite(referenceDb) ||
        referenceDb <= 0.0f) {

        Serial.println(F("[CAL] Referencia dBA invalida."));
        return;
    }

    if (calMetricCount < Config::CAL_AVG_WINDOWS) {
        Serial.println(F("[CAL] Aguarde a coleta de amostras."));
        return;
    }

    const float metric = stableCalibrationMetric();

    if (!std::isfinite(metric) || metric <= 0.0f) {
        Serial.println(F("[CAL] RMS invalido."));
        return;
    }

    calibration.setPoint(point, metric, referenceDb);
    return;
}

  if(u=="CAL SAVE"){calibration.calculateAndSave();return;}
  if(u=="CAL SHOW"){calibration.printStatus();return;}
  if(u=="CAL RESET"){calibration.reset();return;}
  if(u=="SHIFT SHOW"){
    Serial.printf("[SHIFT] atual=%lu | dose=%.2f%% | LAeq=%.1f\n",(unsigned long)currentShiftId,safety.state().dose_pct,safety.state().laeq_shift);
    return;
  }
  if(u=="SHIFT RESET"){
    safety.resetShift();
    saveShiftCheckpoint();
    return;
  }
  if(u=="EPI SHOW"){
    Serial.printf("[EPI] %s | NRRsf=%.1f dB | alvo protegido=%.1f dB(A)\n",Config::PROTECTOR_NAME,Config::PROTECTOR_NRR_SF_DB,Config::PROTECTED_TARGET_DBA); return;
  }
  if(u=="HELP"){printHelp();return;}
  Serial.println(F("[CMD] desconhecido. HELP"));
}

static void pollSerial(){
  while(Serial.available()){
    char c=(char)Serial.read();
    if(c=='\n'||c=='\r'){if(serialLine.length()){handleCommand(serialLine);serialLine="";}}
    else if(serialLine.length()<80) serialLine+=c;
  }
}

void setup(){
  Serial.begin(115200); delay(200); randomSeed(esp_random());
  bootId=generateBootId();
  Serial.println(F("=== NO RUIDO V8.1: INMP441 + FFT + LoRa SX1276 ==="));
  Serial.printf("Firmware=%s | Device=%s | ponto=%s | Boot=",Config::FIRMWARE_VERSION,Config::DEVICE_ID,Config::MONITORING_POINT);
  printBootId(bootId); Serial.println();
  Serial.printf("FFT=%u | Fs=%lu | resolucao=%.3f Hz | A-weighting + SLOW\n",(unsigned)Config::FFT_SIZE,(unsigned long)Config::SAMPLE_RATE,Config::FFT_RESOLUTION_HZ);

  calibration.begin();
  calibration.printStatus();

if (!shiftPrefs.begin("noise_shift", false)) {
    while (true) {
        Serial.println(F("[ERRO] Falha na memoria NVS"));
        delay(2000);
    }
}

  if(!loadShiftCheckpoint())safety.resetShift();
  display.begin();
  sequence.begin("noise_seq81");

  if(!sensor.begin()) while(true){Serial.println(F("[ERRO] INMP441"));delay(2000);}
  if(!radio.begin()) while(true){Serial.println(F("[ERRO] SX1276 - confira 3V3/SPI/antena"));delay(2000);}
  txQueue=xQueueCreate(4,sizeof(NgProto::NoisePacket));
  if(!txQueue)while(true){Serial.println(F("[ERRO] fila LoRa"));delay(2000);}
 if (xTaskCreatePinnedToCore(
    radioTask, "lora_noise", 4096,
    nullptr, 1, nullptr, 0
) != pdPASS) {
    while (true) {
        Serial.println(F("[ERRO] Tarefa LoRa"));
        delay(2000);
    }
}
  nextReportAt=millis()+Config::REPORT_INTERVAL_MS+random(0,Config::REPORT_JITTER_MS+1);
  lastCheckpointAt=millis();
  printHelp();
}


void loop() {
    static uint32_t lastDiag = millis();
    static uint32_t validWindows = 0;
    static uint32_t readErrors = 0;
    static uint32_t fftErrors = 0;

    const uint32_t now = millis();
    const uint32_t elapsed = now - lastDiag;

    if (elapsed >= 10000) {

        const float acquiredTime =
            float(validWindows) *
            float(Config::FFT_SIZE) /
            float(Config::SAMPLE_RATE);

        const float coverage =
            100.0f * acquiredTime /
            (float(elapsed) / 1000.0f);

        Serial.printf(
            "[DIAG I2S] Janelas=%lu | "
            "Erros leitura=%lu | Erros FFT=%lu | "
            "Cobertura estimada=%.2f%%\n",
            (unsigned long)validWindows,
            (unsigned long)readErrors,
            (unsigned long)fftErrors,
            coverage
        );

        validWindows = 0;
        readErrors = 0;
        fftErrors = 0;
        lastDiag = now;
    }

    pollSerial();
    applyPendingShift();

    if (!sensor.readWindow()) {
        ++readErrors;
        return;
    }

    NoiseSpectrumFrame f{};

    if (!spectrum.analyze(
        sensor.samples(),
        sensor.sampleCount(), f)) {

        ++fftErrors;
        return;
    }

    ++validWindows;

    currentSpectrum = f;

  currentMetric=f.a_weighted_rms_fs;
  updateCalibrationMetric(currentMetric);
  const float dba=calibration.convert(currentMetric);
  const float dt=float(Config::FFT_SIZE)/float(Config::SAMPLE_RATE);
  safety.update(dba,dt,calibration.userCalibrated());
  display.update(safety.state(),currentSpectrum);

  static uint32_t lastLive=0;
  if(millis()-lastLive>=1000){
    lastLive=millis(); const auto&s=safety.state();
    Serial.printf("[RUIDO] %.1f dB(A) SLOW | LAeq=%.1f | max=%.1f | FFT=%.1f Hz | dose=%.2f%% | shift=%lu | seguranca=%s | limite=%s | EPI=%s\n",
      s.dba_slow,s.laeq_shift,s.dba_max,f.dominant_hz,s.dose_pct,(unsigned long)currentShiftId,
      s.safety_valid?"VALIDA":"NAO_CALIBRADA",NgProto::noiseStatusName(s.limit_status),NgProto::protectionStatusName(s.protection_status));
  }

  if(currentShiftId!=0 && millis()-lastCheckpointAt>=Config::SHIFT_CHECKPOINT_MS)saveShiftCheckpoint();

  if((int32_t)(millis()-nextReportAt)>=0){
    NgProto::NoisePacket pkt=makePacket();
    if(xQueueSend(txQueue,&pkt,0)!=pdTRUE) Serial.println(F("[LORA] fila cheia; resumo descartado."));
    nextReportAt=millis()+Config::REPORT_INTERVAL_MS+random(0,Config::REPORT_JITTER_MS+1);
  }
}
