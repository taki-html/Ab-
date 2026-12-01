
#include <Arduino.h>
#include <Wire.h>
#include <Preferences.h>
#include <esp_timer.h>
#include <esp_random.h>
#include <cmath>
#include <cstring>

#include "Config.h"
#include "Mpu6050.h"
#include "Barometer.h"
#include "VibrationAnalyzer.h"
#include "VibrationProfile.h"
#include "LoraSender.h"
#include "LoraProtocol.h"
#include "PersistentSequence.h"

// ======================================================
// THE HIVE - V8.2.0
// TRANSMISSOR DE VIBRACAO
// ESP32 + MPU6050 + FFT + LoRa SX1276
// ======================================================

// ======================================================
// OBJETOS PRINCIPAIS
// ======================================================

static Mpu6050 mpu;
static Barometer baro;
static VibrationAnalyzer analyzer;
static VibrationProfile profile;
static LoraSender radio;
static PersistentSequence sequence;

// ======================================================
// BUFFERS DE AQUISICAO
// ======================================================

static float sx[Config::FFT_SIZE];
static float sy[Config::FFT_SIZE];
static float sz[Config::FFT_SIZE];

// ======================================================
// CONFIGURACOES EXPERIMENTAIS DE QUALIDADE
// ======================================================

// Limite de erro da frequencia media de aquisicao
static constexpr float MAX_FS_ERROR_PCT = 1.0f;

// Desvio maximo do intervalo entre amostras
static constexpr uint32_t MAX_SAMPLE_JITTER_US = 200;

// Calibracao estatica
static constexpr uint32_t CAL_SAMPLES = 1000;
static constexpr uint32_t CAL_INTERVAL_MS = 5;

static constexpr float CAL_MAX_STD_G = 0.020f;
static constexpr float CAL_MIN_AXIS_G = 0.80f;
static constexpr float CAL_MAX_AXIS_G = 1.20f;
static constexpr float CAL_MAX_CROSS_AXIS_G = 0.20f;

static constexpr float CAL_MIN_GAIN = 0.80f;
static constexpr float CAL_MAX_GAIN = 1.20f;
static constexpr float CAL_MAX_OFFSET_G = 0.20f;

// ======================================================
// CONFIGURACAO DE RPM
// ======================================================

// Ativar somente apos confirmar experimentalmente
// que a frequencia dominante corresponde a rotacao 1X.

static constexpr bool RPM_1X_CONFIRMED = false;

// ======================================================
// ESTADO GERAL DO SISTEMA
// ======================================================

static QueueHandle_t txQueue = nullptr;

static String serialLine;

static uint32_t nextReportAt = 0;

static VibrationFrame lastFrame{};

static uint8_t lastStatus =
    NgProto::VIB_NO_BASELINE;

static float ambientTempC = NAN;
static int32_t pressurePa = 0;

static bool environmentValid = false;

static uint64_t bootId = 0;

static bool csvMode = false;
static bool rawMode = false;

static bool radioOnline = false;

// ======================================================
// CONTADORES DE DIAGNOSTICO
// ======================================================

static uint32_t sampleOverruns = 0;
static uint32_t i2cErrors = 0;
static uint32_t saturatedSamples = 0;
static uint32_t rejectedWindows = 0;
static uint32_t validWindows = 0;
static uint32_t queueDrops = 0;
static uint32_t timingErrors = 0;

static uint32_t lastProcessingUs = 0;

// ======================================================
// QUALIDADE TEMPORAL DA AQUISICAO
// ======================================================

struct CaptureQuality {

    float effectiveFs = 0.0f;

    float fsErrorPct = 0.0f;

    float jitterRmsUs = 0.0f;

    uint32_t maxJitterUs = 0;

    uint32_t overruns = 0;

    uint32_t saturationCount = 0;

    bool timingValid = false;
};

static CaptureQuality captureQuality{};

// ======================================================
// CALIBRACAO INDIVIDUAL DOS TRES EIXOS
// ======================================================

static constexpr uint32_t CAL_MAGIC =
    0x43414C32u;

static constexpr char CAL_NAMESPACE[] =
    "vib_cal82";

static constexpr char CAL_KEY[] =
    "coeff";

struct CalibrationData {

    uint32_t magic = CAL_MAGIC;

    float offset[3]{
        0.0f,
        0.0f,
        0.0f
    };

    float gain[3]{
        1.0f,
        1.0f,
        1.0f
    };
};

static CalibrationData calibration{};

static bool calibrationAvailable = false;

static bool calibrationMode = false;

static float calibrationFaces[6][3]{};

static bool calibrationFaceValid[6]{};

static const char* FACE_NAMES[6] = {
    "X+",
    "X-",
    "Y+",
    "Y-",
    "Z+",
    "Z-"
};

// ======================================================
// FUNCOES AUXILIARES
// ======================================================

static uint64_t generateBootId() {

    const uint64_t id =
        (uint64_t(esp_random()) << 32) |
        uint64_t(esp_random());

    return id ? id : 1;
}

static int32_t mg(float g) {

    if (!std::isfinite(g)) {
        return 0;
    }

    return int32_t(
        lroundf(g * 1000.0f)
    );
}

static uint16_t p100(float v) {

    if (!std::isfinite(v)) {
        return 0;
    }

    const float x =
        fmaxf(0.0f, v) * 100.0f;

    if (x >= 65535.0f) {
        return 65535;
    }

    return uint16_t(lroundf(x));
}

static int16_t s100(float v) {

    if (!std::isfinite(v)) {
        return 0;
    }

    float x = v * 100.0f;

    if (x > 32767.0f) {
        x = 32767.0f;
    }

    if (x < -32768.0f) {
        x = -32768.0f;
    }

    return int16_t(lroundf(x));
}

static uint32_t positiveScaled(
    float value,
    double scale
) {

    if (
        !std::isfinite(value) ||
        value <= 0.0f
    ) {
        return 0;
    }

    const double scaled =
        double(value) * scale;

    if (scaled >= 4294967295.0) {
        return UINT32_MAX;
    }

    return uint32_t(
        floor(scaled + 0.5)
    );
}

// ======================================================
// VARREDURA I2C
// ======================================================

static bool i2cPresent(uint8_t addr) {

    Wire.beginTransmission(addr);

    return Wire.endTransmission() == 0;
}

static void scanI2C() {

    Serial.println(
        F("[I2C] Varredura do modulo GY-86/GY-87:")
    );

    uint8_t count = 0;

    for (
        uint8_t addr = 1;
        addr < 127;
        ++addr
    ) {

        if (!i2cPresent(addr)) {
            continue;
        }

        ++count;

        const char* label =
            "dispositivo";

        if (
            addr == 0x68 ||
            addr == 0x69
        ) {

            label = "MPU6050";

        } else if (
            addr == Config::BARO_ADDR_1 ||
            addr == Config::BARO_ADDR_2
        ) {

            label = "Barometro";

        } else if (
            addr == Config::MAG_ADDR
        ) {

            label = "Magnetometro";
        }

        Serial.printf(
            "  0x%02X -> %s\n",
            addr,
            label
        );
    }

    if (!count) {

        Serial.println(
            F("  Nenhum dispositivo encontrado.")
        );
    }
}

// ======================================================
// VALIDACAO DOS COEFICIENTES DE CALIBRACAO
// ======================================================

static bool validateCalibration(
    const CalibrationData& c
) {

    if (c.magic != CAL_MAGIC) {
        return false;
    }

    for (
        uint8_t axis = 0;
        axis < 3;
        ++axis
    ) {

        if (
            !std::isfinite(c.offset[axis]) ||
            !std::isfinite(c.gain[axis])
        ) {
            return false;
        }

        if (
            fabsf(c.offset[axis]) >
            CAL_MAX_OFFSET_G
        ) {
            return false;
        }

        if (
            c.gain[axis] < CAL_MIN_GAIN ||
            c.gain[axis] > CAL_MAX_GAIN
        ) {
            return false;
        }
    }

    return true;
}

// ======================================================
// EXIBICAO DA CALIBRACAO
// ======================================================

static void printCalibration() {

    Serial.println(
        F("========================================")
    );

    Serial.printf(
        "[CAL] Calibracao salva: %s\n",
        calibrationAvailable ? "SIM" : "NAO"
    );

    for (
        uint8_t axis = 0;
        axis < 3;
        ++axis
    ) {

        Serial.printf(
            "[CAL] Eixo %c | offset=%.7f g | ganho=%.7f\n",
            "XYZ"[axis],
            calibration.offset[axis],
            calibration.gain[axis]
        );
    }

    Serial.println(
        F("========================================")
    );
}

// ======================================================
// CARREGAMENTO DA CALIBRACAO NVS
// ======================================================

static void loadCalibration() {

    calibration = CalibrationData{};

    calibrationAvailable = false;

    Preferences p;

    if (p.begin(CAL_NAMESPACE, true)) {

        if (
            p.getBytesLength(CAL_KEY) ==
            sizeof(CalibrationData)
        ) {

            CalibrationData loaded{};

            const size_t bytesRead =
                p.getBytes(
                    CAL_KEY,
                    &loaded,
                    sizeof(loaded)
                );

            if (
                bytesRead == sizeof(loaded) &&
                validateCalibration(loaded)
            ) {

                calibration = loaded;

                calibrationAvailable = true;
            }
        }

        p.end();
    }

    printCalibration();
}

// ======================================================
// INVALIDACAO DA BASELINE
//
// Mudancas na calibracao alteram as medicoes.
// Uma baseline antiga nao deve ser reutilizada.
// ======================================================

static bool invalidateBaseline() {

    profile.reset();

    Preferences p;

    if (!p.begin("vib_base82", false)) {

        Serial.println(
            F("[CAL] ERRO ao verificar baseline.")
        );

        return false;
    }

    const bool oldProfileExists =
        p.isKey("b");

    p.end();

    if (oldProfileExists) {

        Serial.println(
            F("[CAL] ERRO: baseline anterior ainda existe.")
        );

        return false;
    }

    // Recarrega o estado do perfil, garantindo
    // que nenhum perfil antigo permaneça ativo.

    profile.begin();

    lastStatus =
        NgProto::VIB_NO_BASELINE;

    return true;
}

// ======================================================
// APLICACAO DA CALIBRACAO
// ======================================================

static void applyCalibration(
    const AccelSample& a,
    float& x,
    float& y,
    float& z
) {

    if (!calibrationAvailable) {

        // Utiliza a leitura original do driver.
        x = a.x;
        y = a.y;
        z = a.z;

        return;
    }

    // Utiliza diretamente os dados brutos para
    // evitar aplicar duas calibracoes.

    const float rawX =
        float(a.rawX) /
        Config::ACCEL_LSB_PER_G;

    const float rawY =
        float(a.rawY) /
        Config::ACCEL_LSB_PER_G;

    const float rawZ =
        float(a.rawZ) /
        Config::ACCEL_LSB_PER_G;

    x =
        (rawX - calibration.offset[0]) *
        calibration.gain[0];

    y =
        (rawY - calibration.offset[1]) *
        calibration.gain[1];

    z =
        (rawZ - calibration.offset[2]) *
        calibration.gain[2];
}

// ======================================================
// INICIO DA CALIBRACAO
// ======================================================

static void startCalibration() {

    if (profile.isLearning()) {

        Serial.println(
            F("[CAL] Encerre o aprendizado da baseline primeiro.")
        );

        return;
    }

    calibrationMode = true;

    memset(
        calibrationFaces,
        0,
        sizeof(calibrationFaces)
    );

    memset(
        calibrationFaceValid,
        0,
        sizeof(calibrationFaceValid)
    );

    // Descarta pacotes ainda na fila.
    // Uma transmissao ja iniciada pode terminar.

    if (txQueue != nullptr) {
        xQueueReset(txQueue);
    }

    Serial.println(
        F("[CAL] Calibracao iniciada.")
    );

    Serial.println(
        F("[CAL] Posicione o sensor em X+, X-, Y+, Y-, Z+, Z-.")
    );

    Serial.println(
        F("[CAL] Envie CAL X+, CAL X-, CAL Y+, CAL Y-, CAL Z+, CAL Z-.")
    );

    Serial.println(
        F("[CAL] Mantenha o sensor imovel durante cada coleta.")
    );

    Serial.println(
        F("[CAL] A transmissao de novas medicoes esta pausada.")
    );
}

// ======================================================
// CAPTURA DE UMA ORIENTACAO DE CALIBRACAO
// ======================================================

static bool captureCalibrationFace(
    uint8_t face
) {

    if (
        !calibrationMode ||
        face >= 6
    ) {

        Serial.println(
            F("[CAL] Execute CAL START primeiro.")
        );

        return false;
    }

    // Uma nova tentativa substitui a anterior.

    calibrationFaceValid[face] = false;

    const uint8_t axis = face / 2;

    const float sign =
        (face % 2 == 0)
        ? 1.0f
        : -1.0f;

    Serial.printf(
        "[CAL] Coletando orientacao %s...\n",
        FACE_NAMES[face]
    );

    // Aguarda estabilizacao mecanica.

    delay(2000);

    double mean[3]{};
    double m2[3]{};

    for (
        uint32_t i = 0;
        i < CAL_SAMPLES;
        ++i
    ) {

        AccelSample a{};

        if (
            !mpu.read(a) ||
            a.saturated
        ) {

            Serial.println(
                F("[CAL] ERRO de leitura ou saturacao.")
            );

            return false;
        }

        const double values[3] = {

            double(a.rawX) /
            Config::ACCEL_LSB_PER_G,

            double(a.rawY) /
            Config::ACCEL_LSB_PER_G,

            double(a.rawZ) /
            Config::ACCEL_LSB_PER_G
        };

        // Algoritmo incremental de Welford.

        for (
            uint8_t j = 0;
            j < 3;
            ++j
        ) {

            const double delta =
                values[j] - mean[j];

            mean[j] +=
                delta / double(i + 1);

            m2[j] +=
                delta *
                (values[j] - mean[j]);
        }

        delay(CAL_INTERVAL_MS);
    }

    double stdDev[3]{};

    for (
        uint8_t j = 0;
        j < 3;
        ++j
    ) {

        stdDev[j] =
            sqrt(
                fmax(
                    0.0,
                    m2[j] /
                    double(CAL_SAMPLES - 1)
                )
            );

        if (
            stdDev[j] >
            CAL_MAX_STD_G
        ) {

            Serial.println(
                F("[CAL] Sensor instavel. Repita a orientacao.")
            );

            return false;
        }
    }

    // Confirma que o eixo selecionado
    // esta aproximadamente alinhado com a gravidade.

    const double expectedAxis =
        sign * mean[axis];

    if (
        expectedAxis < CAL_MIN_AXIS_G ||
        expectedAxis > CAL_MAX_AXIS_G
    ) {

        Serial.printf(
            "[CAL] Orientacao incorreta. X=%.4f Y=%.4f Z=%.4f g\n",
            mean[0],
            mean[1],
            mean[2]
        );

        return false;
    }

    // Verifica os outros dois eixos.

    for (
        uint8_t j = 0;
        j < 3;
        ++j
    ) {

        if (j == axis) {
            continue;
        }

        if (
            fabs(mean[j]) >
            CAL_MAX_CROSS_AXIS_G
        ) {

            Serial.println(
                F("[CAL] Inclinação excessiva. Reposicione o sensor.")
            );

            return false;
        }
    }

    // Armazena as medias da orientacao.

    for (
        uint8_t j = 0;
        j < 3;
        ++j
    ) {

        calibrationFaces[face][j] =
            float(mean[j]);
    }

    calibrationFaceValid[face] = true;

    Serial.printf(
        "[CAL] %s ACEITO | X=%.6f Y=%.6f Z=%.6f g\n",
        FACE_NAMES[face],
        mean[0],
        mean[1],
        mean[2]
    );

    Serial.printf(
        "[CAL] STD X=%.6f Y=%.6f Z=%.6f g\n",
        stdDev[0],
        stdDev[1],
        stdDev[2]
    );

    uint8_t completed = 0;

    for (
        uint8_t i = 0;
        i < 6;
        ++i
    ) {

        if (calibrationFaceValid[i]) {
            ++completed;
        }
    }

    Serial.printf(
        "[CAL] Progresso: %u/6 orientacoes\n",
        unsigned(completed)
    );

    return true;
}

// ======================================================
// CALCULO E SALVAMENTO DOS COEFICIENTES
// ======================================================

static bool saveCalibration() {

    if (!calibrationMode) {

        Serial.println(
            F("[CAL] Execute CAL START primeiro.")
        );

        return false;
    }

    for (
        uint8_t i = 0;
        i < 6;
        ++i
    ) {

        if (!calibrationFaceValid[i]) {

            Serial.printf(
                "[CAL] Falta orientacao %s\n",
                FACE_NAMES[i]
            );

            return false;
        }
    }

    CalibrationData candidate{};

    for (
        uint8_t axis = 0;
        axis < 3;
        ++axis
    ) {

        const float positive =
            calibrationFaces[axis * 2][axis];

        const float negative =
            calibrationFaces[axis * 2 + 1][axis];

        const float difference =
            positive - negative;

        if (difference <= 0.0f) {

            Serial.println(
                F("[CAL] Diferenca de escala invalida.")
            );

            return false;
        }

        // Offset em g:
        //
        // b = (a+ + a-) / 2

        candidate.offset[axis] =
            (positive + negative) / 2.0f;

        // Ganho individual:
        //
        // k = 2 / (a+ - a-)

        candidate.gain[axis] =
            2.0f / difference;
    }

    if (!validateCalibration(candidate)) {

        Serial.println(
            F("[CAL] Coeficientes fora dos limites esperados.")
        );

        return false;
    }

    // Invalida a baseline antes de trocar a calibracao.

    if (!invalidateBaseline()) {

        Serial.println(
            F("[CAL] Salvamento cancelado.")
        );

        return false;
    }

    Preferences p;

    if (!p.begin(CAL_NAMESPACE, false)) {

        Serial.println(
            F("[CAL] ERRO ao abrir NVS.")
        );

        return false;
    }

    const size_t written =
        p.putBytes(
            CAL_KEY,
            &candidate,
            sizeof(candidate)
        );

    CalibrationData verified{};

    const size_t readBytes =
        p.getBytes(
            CAL_KEY,
            &verified,
            sizeof(verified)
        );

    p.end();

    if (
        written != sizeof(candidate) ||
        readBytes != sizeof(verified) ||
        !validateCalibration(verified) ||
        memcmp(
            &candidate,
            &verified,
            sizeof(candidate)
        ) != 0
    ) {

        Serial.println(
            F("[CAL] ERRO ao verificar gravacao.")
        );

        return false;
    }

    calibration = verified;

    calibrationAvailable = true;

    calibrationMode = false;

    lastFrame = VibrationFrame{};

    nextReportAt =
        millis() +
        Config::REPORT_INTERVAL_MS;

    Serial.println(
        F("[CAL] Calibracao salva e verificada.")
    );

    Serial.println(
        F("[CAL] Novo aprendizado da baseline necessario.")
    );

    printCalibration();

    return true;
}

// ======================================================
// RESET DA CALIBRACAO
// ======================================================

static void resetCalibration() {

    if (!invalidateBaseline()) {
        return;
    }

    Preferences p;

    if (!p.begin(CAL_NAMESPACE, false)) {

        Serial.println(
            F("[CAL] ERRO ao abrir NVS.")
        );

        return;
    }

    bool removed = true;

    if (p.isKey(CAL_KEY)) {

        removed =
            p.remove(CAL_KEY);
    }

    p.end();

    if (!removed) {

        Serial.println(
            F("[CAL] ERRO ao remover calibracao.")
        );

        return;
    }

    calibration =
        CalibrationData{};

    calibrationAvailable = false;
    calibrationMode = false;

    lastFrame =
        VibrationFrame{};

    if (txQueue != nullptr) {
        xQueueReset(txQueue);
    }

    Serial.println(
        F("[CAL] Calibracao restaurada para valores nominais.")
    );

    printCalibration();
}

// ======================================================
// AQUISICAO TEMPORAL DAS AMOSTRAS
// ======================================================

static bool capture() {

    captureQuality =
        CaptureQuality{};

    const int64_t period =
        1000000LL /
        Config::SAMPLE_RATE;

    int64_t target =
        esp_timer_get_time();

    int64_t firstTime = 0;
    int64_t lastTime = 0;
    int64_t previousTime = 0;

    double jitterSquaredSum = 0.0;

    // ==================================================
    // CAPTURA DA JANELA COMPLETA
    // ==================================================

    for (
        size_t i = 0;
        i < Config::FFT_SIZE;
        ++i
    ) {

        int64_t now =
            esp_timer_get_time();

        while (now < target) {

            const int64_t remaining =
                target - now;

            if (remaining > 80) {

                delayMicroseconds(
                    uint32_t(remaining - 40)
                );
            }

            now =
                esp_timer_get_time();
        }

        // Marca o inicio da leitura I2C.

        const int64_t sampleTime =
            esp_timer_get_time();

        // ----------------------------------------------
        // DETECCAO DE ATRASOS
        // ----------------------------------------------

        if (
            sampleTime - target >= period
        ) {

            ++sampleOverruns;

            ++captureQuality.overruns;

            ++timingErrors;

            // Nao tenta recuperar amostras perdidas
            // realizando leituras em rajada.

            return false;
        }

        // ----------------------------------------------
        // CALCULO DO JITTER TEMPORAL
        // ----------------------------------------------

        if (i == 0) {

            firstTime = sampleTime;

        } else {

            const int64_t interval =
                sampleTime -
                previousTime;

            const int64_t deviation =
                interval - period;

            const uint32_t jitter =
                uint32_t(
                    deviation < 0
                    ? -deviation
                    : deviation
                );

            jitterSquaredSum +=
                double(jitter) *
                double(jitter);

            if (
                jitter >
                captureQuality.maxJitterUs
            ) {

                captureQuality.maxJitterUs =
                    jitter;
            }
        }

        previousTime =
            sampleTime;

        lastTime =
            sampleTime;

        // ----------------------------------------------
        // LEITURA DO MPU6050
        // ----------------------------------------------

        AccelSample a{};

        if (!mpu.read(a)) {

            ++i2cErrors;

            return false;
        }

        // ----------------------------------------------
        // DETECCAO DE SATURACAO
        // ----------------------------------------------

        if (a.saturated) {

            ++saturatedSamples;

            ++captureQuality.saturationCount;
        }

        // ----------------------------------------------
        // CALIBRACAO DOS TRES EIXOS
        // ----------------------------------------------

        applyCalibration(
            a,
            sx[i],
            sy[i],
            sz[i]
        );

        if (
            !std::isfinite(sx[i]) ||
            !std::isfinite(sy[i]) ||
            !std::isfinite(sz[i])
        ) {

            return false;
        }

        target += period;
    }

    // ==================================================
    // FREQUENCIA EFETIVA DE AQUISICAO
    // ==================================================

    const int64_t elapsedUs =
        lastTime - firstTime;

    if (elapsedUs <= 0) {
        return false;
    }

    captureQuality.effectiveFs =
        float(
            double(Config::FFT_SIZE - 1) *
            1000000.0 /
            double(elapsedUs)
        );

    captureQuality.fsErrorPct =
        100.0f *
        fabsf(
            captureQuality.effectiveFs -
            Config::SAMPLE_RATE
        ) /
        Config::SAMPLE_RATE;

    captureQuality.jitterRmsUs =
        float(
            sqrt(
                jitterSquaredSum /
                double(Config::FFT_SIZE - 1)
            )
        );

    // ==================================================
    // VALIDACAO DA QUALIDADE TEMPORAL
    // ==================================================

    captureQuality.timingValid =

        captureQuality.overruns == 0 &&

        captureQuality.fsErrorPct <=
        MAX_FS_ERROR_PCT &&

        captureQuality.maxJitterUs <=
        MAX_SAMPLE_JITTER_US;

    if (!captureQuality.timingValid) {

        ++timingErrors;

        return false;
    }

    // Rejeita janelas potencialmente recortadas.

    if (
        captureQuality.saturationCount > 0
    ) {

        return false;
    }

    return true;
}

// ======================================================
// LEITURA DO BAROMETRO
// ======================================================

static void updateEnvironment() {

    float t = 0.0f;

    int32_t p = 0;

    environmentValid =
        baro.read(t, p) &&
        std::isfinite(t) &&
        p > 0;

    if (environmentValid) {

        ambientTempC = t;

        pressurePa = p;

    } else {

        ambientTempC = NAN;

        pressurePa = 0;
    }
}

// ======================================================
// VALIDACAO DA ESTIMATIVA DE RPM
// ======================================================

static bool rpmValid(
    const VibrationFrame& f
) {

    return

        RPM_1X_CONFIRMED &&

        f.valid &&

        f.frequency_valid &&

        std::isfinite(f.dominant_hz) &&

        f.dominant_hz > 0.0f;
}

static float estimatedRpm(
    const VibrationFrame& f
) {

    if (!rpmValid(f)) {
        return 0.0f;
    }

    return f.dominant_hz * 60.0f;
}

// ======================================================
// CONSTRUCAO DO PACOTE LORA
//
// Mantem o protocolo original do Gateway.
// Nenhuma alteracao no formato binario.
// ======================================================

static NgProto::VibrationPacket makePacket() {

    NgProto::VibrationPacket p{};

    // ----------------------------------------------
    // CABECALHO
    // ----------------------------------------------

    p.h.magic = NgProto::MAGIC;

    p.h.version = NgProto::VERSION;

    p.h.type = NgProto::PKT_VIBRATION;

    p.h.source = Config::NODE_ID;

    p.h.destination =
        Config::GATEWAY_NODE_ID;

    p.h.payload_size =
        sizeof(NgProto::VibrationPayload);

    p.h.boot_id = bootId;

    p.h.seq = sequence.next();

    // ----------------------------------------------
    // ACELERACAO
    // ----------------------------------------------

    p.p.rms_x_mg =
        mg(lastFrame.rms_g[0]);

    p.p.rms_y_mg =
        mg(lastFrame.rms_g[1]);

    p.p.rms_z_mg =
        mg(lastFrame.rms_g[2]);

    p.p.rms_vector_mg =
        mg(lastFrame.rms_vector_g);

    p.p.peak_mg =
        mg(lastFrame.peak_g);

    // ----------------------------------------------
    // VELOCIDADE E DESLOCAMENTO
    // ----------------------------------------------

    p.p.velocity_rms_mm_s_x100 =
        positiveScaled(
            lastFrame.velocity_rms_mm_s,
            100.0
        );

    p.p.displacement_rms_um_x100 =
        positiveScaled(
            lastFrame.displacement_rms_um,
            100.0
        );

    // ----------------------------------------------
    // FREQUENCIAS DOMINANTES
    //
    // Zero representa frequencia indisponivel
    // nesta versao experimental.
    // ----------------------------------------------

    if (lastFrame.frequency_valid) {

        p.p.dominant_hz_x100 =
            positiveScaled(
                lastFrame.dominant_hz,
                100.0
            );

        p.p.peak2_hz_x100 =
            positiveScaled(
                lastFrame.peak2_hz,
                100.0
            );

        p.p.peak3_hz_x100 =
            positiveScaled(
                lastFrame.peak3_hz,
                100.0
            );

    } else {

        p.p.dominant_hz_x100 = 0;

        p.p.peak2_hz_x100 = 0;

        p.p.peak3_hz_x100 = 0;
    }

    // RPM somente quando a componente 1X
    // estiver confirmada para a maquina.

    p.p.dominant_rpm =
        positiveScaled(
            estimatedRpm(lastFrame),
            1.0
        );

    // ----------------------------------------------
    // FATOR DE CRISTA E AMBIENTE
    // ----------------------------------------------

    p.p.crest_factor_x100 =
        p100(lastFrame.crest_factor);

    p.p.ambient_temp_c_x100 =
        s100(ambientTempC);

    p.p.pressure_pa =
        environmentValid
        ? uint32_t(pressurePa)
        : 0;

    // ----------------------------------------------
    // CLASSIFICACAO
    // ----------------------------------------------

    p.p.dominant_axis =
        lastFrame.dominant_axis;

    p.p.condition_status =
        lastStatus;

    p.p.environment_valid =
        environmentValid ? 1 : 0;

    p.p.machine_id =
        Config::MACHINE_ID;

    for (
        uint8_t i = 0;
        i < NgProto::VIB_BANDS;
        ++i
    ) {

        p.p.band_pct_x100[i] =
            p100(
                lastFrame.band_percent[i]
            );
    }

    p.crc32 =
        NgProto::packetCrc(p);

    return p;
}

// ======================================================
// TAREFA DE COMUNICACAO LORA
// ======================================================

static void radioTask(void*) {

    NgProto::VibrationPacket p{};

    for (;;) {

        if (
            xQueueReceive(
                txQueue,
                &p,
                portMAX_DELAY
            ) == pdTRUE
        ) {

            radio.send(p);
        }
    }
}

// ======================================================
// DIAGNOSTICO DOS DADOS BRUTOS
// ======================================================

static void showRaw() {

    AccelSample a{};

    if (!mpu.read(a)) {

        ++i2cErrors;

        Serial.println(
            F("[RAW] ERRO de leitura.")
        );

        return;
    }

    float x;
    float y;
    float z;

    applyCalibration(
        a,
        x,
        y,
        z
    );

    const float magnitude =
        sqrtf(
            x*x +
            y*y +
            z*z
        );

    Serial.printf(
        "[RAW] X=%d Y=%d Z=%d | "
        "Xg=%.6f Yg=%.6f Zg=%.6f | "
        "|a|=%.6f g | SAT=%s\n",

        int(a.rawX),
        int(a.rawY),
        int(a.rawZ),

        x,
        y,
        z,

        magnitude,

        a.saturated ? "SIM" : "NAO"
    );
}

// ======================================================
// DIAGNOSTICO GERAL
// ======================================================

static void printDiagnostics() {

    Serial.println(
        F("========================================")
    );

    Serial.println(
        F("[DIAG] THE HIVE V8.2.0")
    );

    Serial.printf(
        "[DIAG] Uptime: %lu s\n",
        (unsigned long)(millis() / 1000)
    );

    Serial.printf(
        "[DIAG] Heap livre: %lu bytes\n",
        (unsigned long)ESP.getFreeHeap()
    );

    Serial.printf(
        "[DIAG] Heap minimo: %lu bytes\n",
        (unsigned long)ESP.getMinFreeHeap()
    );

    Serial.printf(
        "[DIAG] LoRa: %s | NSS=%d\n",
        radioOnline ? "OK" : "OFFLINE",
        Config::LORA_NSS
    );

    Serial.printf(
        "[DIAG] Janelas validas: %lu\n",
        (unsigned long)validWindows
    );

    Serial.printf(
        "[DIAG] Janelas rejeitadas: %lu\n",
        (unsigned long)rejectedWindows
    );

    Serial.printf(
        "[DIAG] Falhas I2C: %lu\n",
        (unsigned long)i2cErrors
    );

    Serial.printf(
        "[DIAG] Amostras saturadas: %lu\n",
        (unsigned long)saturatedSamples
    );

    Serial.printf(
        "[DIAG] Overruns: %lu\n",
        (unsigned long)sampleOverruns
    );

    Serial.printf(
        "[DIAG] Erros temporais: %lu\n",
        (unsigned long)timingErrors
    );

    Serial.printf(
        "[DIAG] Descartes LoRa: %lu\n",
        (unsigned long)queueDrops
    );

    Serial.printf(
        "[DIAG] Fs efetiva: %.4f Hz\n",
        captureQuality.effectiveFs
    );

    Serial.printf(
        "[DIAG] Erro Fs: %.5f %%\n",
        captureQuality.fsErrorPct
    );

    Serial.printf(
        "[DIAG] Jitter RMS: %.3f us\n",
        captureQuality.jitterRmsUs
    );

    Serial.printf(
        "[DIAG] Jitter maximo: %lu us\n",
        (unsigned long)
        captureQuality.maxJitterUs
    );

    Serial.printf(
        "[DIAG] Processamento FFT: %.3f ms\n",
        lastProcessingUs / 1000.0f
    );

    Serial.printf(
        "[DIAG] Calibracao: %s\n",
        calibrationAvailable
        ? "ATIVA"
        : "NOMINAL"
    );

    Serial.println(
        F("========================================")
    );
}

// ======================================================
// MODO CSV PARA VALIDACAO EXPERIMENTAL
// ======================================================

static void csvHeader() {

    Serial.println(
        F("tempo_ms,rms_x_g,rms_y_g,rms_z_g,"
          "rms_vector_g,spectral_rms_g,"
          "velocity_mm_s,displacement_um,"
          "f1_candidate_hz,f2_candidate_hz,"
          "f3_candidate_hz,rpm,"
          "peak_snr_db,concentration_pct,"
          "frequency_valid,rpm_valid,"
          "crest_factor,fs_hz,jitter_rms_us,"
          "jitter_max_us,fft_time_us,"
          "temperature_c,pressure_pa,"
          "calibrated,status")
    );
}

static void printCsv(
    const VibrationFrame& f
) {

    Serial.printf(
        "%lu,"
        "%.7f,%.7f,%.7f,"
        "%.7f,%.7f,"
        "%.6f,%.6f,"
        "%.5f,%.5f,%.5f,%.3f,"
        "%.4f,%.4f,"
        "%u,%u,"
        "%.5f,%.5f,%.3f,"
        "%lu,%lu,"
        "%.3f,%ld,%u,%u\n",

        (unsigned long)millis(),

        f.rms_g[0],
        f.rms_g[1],
        f.rms_g[2],

        f.rms_vector_g,
        f.spectral_rms_g,

        f.velocity_rms_mm_s,
        f.displacement_rms_um,

        f.dominant_hz,
        f.peak2_hz,
        f.peak3_hz,

        estimatedRpm(f),

        f.peak_snr_db,
        f.spectral_confidence_pct,

        unsigned(f.frequency_valid),
        unsigned(rpmValid(f)),

        f.crest_factor,

        captureQuality.effectiveFs,

        captureQuality.jitterRmsUs,

        (unsigned long)
        captureQuality.maxJitterUs,

        (unsigned long)
        lastProcessingUs,

        ambientTempC,

        (long)pressurePa,

        unsigned(calibrationAvailable),

        unsigned(lastStatus)
    );
}

// ======================================================
// EXIBICAO NORMAL DAS MEDICOES
// ======================================================

static void printVibration(
    const VibrationFrame& f
) {

    Serial.printf(
        "[VIB] RMS=%.5f g | "
        "RMS banda=%.5f g | "
        "vel=%.4f mm/s | "
        "desloc=%.4f um | "
        "crest=%.3f\n",

        f.rms_vector_g,
        f.spectral_rms_g,
        f.velocity_rms_mm_s,
        f.displacement_rms_um,
        f.crest_factor
    );

    if (f.frequency_valid) {

        Serial.printf(
            "[FFT] f1=%.4f Hz | "
            "f2=%.4f Hz | "
            "f3=%.4f Hz | "
            "eixo=%c\n",

            f.dominant_hz,
            f.peak2_hz,
            f.peak3_hz,

            "XYZ"[f.dominant_axis % 3]
        );

    } else {

        Serial.printf(
            "[FFT] Pico candidato=%.4f Hz | "
            "FREQUENCIA NAO VALIDADA\n",

            f.dominant_hz
        );
    }

    if (rpmValid(f)) {

        Serial.printf(
            "[RPM] Estimativa=%.2f rpm\n",

            estimatedRpm(f)
        );

    } else {

        Serial.println(
            F("[RPM] INDISPONIVEL")
        );
    }

    Serial.printf(
        "[QUAL] Pico/fundo=%.2f dB | "
        "Concentracao=%.2f %% | "
        "Fs=%.3f Hz | "
        "Jitter RMS=%.2f us | "
        "Jitter max=%lu us | "
        "FFT=%.2f ms\n",

        f.peak_snr_db,

        f.spectral_confidence_pct,

        captureQuality.effectiveFs,

        captureQuality.jitterRmsUs,

        (unsigned long)
        captureQuality.maxJitterUs,

        lastProcessingUs / 1000.0f
    );

    Serial.printf(
        "[STATUS] %s | "
        "CAL=%s | "
        "Rejeitadas=%lu\n",

        NgProto::vibrationStatusName(
            lastStatus
        ),

        calibrationAvailable
        ? "ATIVA"
        : "NOMINAL",

        (unsigned long)
        rejectedWindows
    );
}

// ======================================================
// MENU DE COMANDOS
// ======================================================

static void help() {

    Serial.println(
        F("\n========== THE HIVE V8.2 ==========")
    );

    Serial.println(
        F("HELP       -> Lista de comandos")
    );

    Serial.println(
        F("DIAG       -> Diagnostico geral")
    );

    Serial.println(
        F("I2C SCAN   -> Dispositivos I2C")
    );

    Serial.println(
        F("ENV SHOW   -> Temperatura e pressao")
    );

    Serial.println(
        F("RAW SHOW   -> Uma leitura bruta")
    );

    Serial.println(
        F("RAW ON     -> Leituras continuas")
    );

    Serial.println(
        F("RAW OFF    -> Retorna ao modo vibracao")
    );

    Serial.println(
        F("CSV ON     -> Exportacao de medicoes")
    );

    Serial.println(
        F("CSV OFF    -> Desativa CSV")
    );

    Serial.println(
        F("\nCAL START  -> Iniciar calibracao")
    );

    Serial.println(
        F("CAL X+     -> Calibrar X positivo")
    );

    Serial.println(
        F("CAL X-     -> Calibrar X negativo")
    );

    Serial.println(
        F("CAL Y+     -> Calibrar Y positivo")
    );

    Serial.println(
        F("CAL Y-     -> Calibrar Y negativo")
    );

    Serial.println(
        F("CAL Z+     -> Calibrar Z positivo")
    );

    Serial.println(
        F("CAL Z-     -> Calibrar Z negativo")
    );

    Serial.println(
        F("CAL SAVE   -> Calcular e salvar")
    );

    Serial.println(
        F("CAL SHOW   -> Mostrar coeficientes")
    );

    Serial.println(
        F("CAL RESET  -> Restaurar nominal")
    );

    Serial.println(
        F("CAL CANCEL -> Cancelar calibracao")
    );

    Serial.println(
        F("\nBASE START -> Aprender maquina saudavel")
    );

    Serial.println(
        F("BASE SAVE  -> Salvar baseline")
    );

    Serial.println(
        F("BASE SHOW  -> Mostrar baseline")
    );

    Serial.println(
        F("BASE RESET -> Apagar baseline")
    );

    Serial.println(
        F("REF SHOW   -> Mostrar referencias")
    );

    Serial.println(
        F("====================================\n")
    );
}

// ======================================================
// INTERPRETACAO DOS COMANDOS SERIAIS
// ======================================================

static void cmd(String c) {

    c.trim();

    c.toUpperCase();

    // ----------------------------------------------
    // COMANDOS GERAIS
    // ----------------------------------------------

    if (c == "HELP") {
        help();
        return;
    }

    if (c == "DIAG") {
        printDiagnostics();
        return;
    }

    if (c == "I2C SCAN") {
        scanI2C();
        return;
    }

    if (c == "ENV SHOW") {

        updateEnvironment();

        if (environmentValid) {

            Serial.printf(
                "[ENV] T=%.3f C | P=%.3f hPa\n",

                ambientTempC,

                pressurePa / 100.0f
            );

        } else {

            Serial.println(
                F("[ENV] Barometro indisponivel.")
            );
        }

        return;
    }

    // ----------------------------------------------
    // MODO RAW
    // ----------------------------------------------

    if (c == "RAW SHOW") {

        showRaw();

        return;
    }

    if (c == "RAW ON") {

        rawMode = true;

        csvMode = false;

        if (txQueue != nullptr) {
            xQueueReset(txQueue);
        }

        Serial.println(
            F("[RAW] Modo continuo ativado.")
        );

        return;
    }

    if (c == "RAW OFF") {

        rawMode = false;

        Serial.println(
            F("[RAW] Modo continuo desativado.")
        );

        return;
    }

    // ----------------------------------------------
    // MODO CSV
    // ----------------------------------------------

    if (c == "CSV ON") {

        csvMode = true;

        rawMode = false;

        csvHeader();

        return;
    }

    if (c == "CSV OFF") {

        csvMode = false;

        Serial.println(
            F("[CSV] Exportacao encerrada.")
        );

        return;
    }

    // ----------------------------------------------
    // CALIBRACAO
    // ----------------------------------------------

    if (c == "CAL START") {

        rawMode = false;

        csvMode = false;

        startCalibration();

        return;
    }

    if (c == "CAL SHOW") {

        printCalibration();

        return;
    }

    if (c == "CAL SAVE") {

        saveCalibration();

        return;
    }

    if (c == "CAL RESET") {

        resetCalibration();

        return;
    }

    if (c == "CAL CANCEL") {

        calibrationMode = false;

        Serial.println(
            F("[CAL] Calibracao cancelada.")
        );

        return;
    }

    for (
        uint8_t face = 0;
        face < 6;
        ++face
    ) {

        const String expected =
            String("CAL ") +
            FACE_NAMES[face];

        if (c == expected) {

            captureCalibrationFace(face);

            return;
        }
    }

    // ----------------------------------------------
    // BASELINE
    // ----------------------------------------------

    if (c == "BASE START") {

        if (
            calibrationMode ||
            rawMode
        ) {

            Serial.println(
                F("[BASE] Encerre o modo CAL ou RAW primeiro.")
            );

            return;
        }

        profile.startLearning();

        return;
    }

    if (c == "BASE SAVE") {

        profile.saveLearning();

        return;
    }

    if (
        c == "BASE SHOW" ||
        c == "REF SHOW"
    ) {

        profile.print();

        return;
    }

    if (c == "BASE RESET") {

        profile.reset();

        return;
    }

    Serial.println(
        F("[CMD] Comando desconhecido. Digite HELP.")
    );
}

// ======================================================
// LEITURA DA PORTA SERIAL
// ======================================================

static void pollSerial() {

    while (Serial.available()) {

        const char c =
            Serial.read();

        if (
            c == '\n' ||
            c == '\r'
        ) {

            if (serialLine.length()) {

                cmd(serialLine);

                serialLine = "";
            }

        } else if (
            serialLine.length() < 80
        ) {

            serialLine += c;
        }
    }
}

// ======================================================
// SETUP
// ======================================================

void setup() {

    Serial.begin(115200);

    delay(250);

    randomSeed(esp_random());

    bootId = generateBootId();

    Serial.println(
        F("\n========================================")
    );

    Serial.println(
        F("THE HIVE - TRANSMISSOR VIBRACAO")
    );

    Serial.println(
        F("ESP32 + MPU6050 + FFT + LoRa")
    );

    Serial.println(
        F("========================================")
    );

    Serial.printf(
        "Firmware=%s\n",
        Config::FIRMWARE_VERSION
    );

    Serial.printf(
        "Device=%s\n",
        Config::DEVICE_ID
    );

    Serial.printf(
        "Maquina=%s\n",
        Config::MACHINE_NAME
    );

    Serial.printf(
        "Ponto=%s\n",
        Config::MONITORING_POINT
    );

    Serial.printf(
        "Boot=%08lX%08lX\n",

        (unsigned long)(bootId >> 32),

        (unsigned long)
        (bootId & 0xFFFFFFFFu)
    );

    // ----------------------------------------------
    // PARAMETROS DE AQUISICAO
    // ----------------------------------------------

    Serial.printf(
        "[DSP] Fs nominal=%lu Hz\n",

        (unsigned long)
        Config::SAMPLE_RATE
    );

    Serial.printf(
        "[DSP] FFT=%u amostras\n",

        unsigned(
            Config::FFT_SIZE
        )
    );

    Serial.printf(
        "[DSP] Espacamento FFT=%.6f Hz\n",

        Config::FFT_RESOLUTION_HZ
    );

    Serial.printf(
        "[DSP] Janela=%.4f s\n",

        Config::FFT_WINDOW_SECONDS
    );

    Serial.printf(
        "[DSP] Faixa=%.1f a %.1f Hz\n",

        Config::ANALYSIS_MIN_HZ,

        Config::ANALYSIS_MAX_HZ
    );

    Serial.printf(
        "[DSP] Integracao velocidade=%.1f a %.1f Hz\n",

        Config::VELOCITY_MIN_HZ,

        Config::ANALYSIS_MAX_HZ
    );

    Serial.printf(
        "[DSP] Integracao deslocamento=%.1f a %.1f Hz\n",

        Config::DISPLACEMENT_MIN_HZ,

        Config::ANALYSIS_MAX_HZ
    );

    Serial.printf(
        "[DSP] Escala=+/-%.0f g\n",

        Config::ACCEL_RANGE_G
    );

    // ----------------------------------------------
    // PINAGEM
    // ----------------------------------------------

    Serial.printf(
        "[I2C] SDA=%d SCL=%d\n",

        Config::I2C_SDA,

        Config::I2C_SCL
    );

    Serial.printf(
        "[LORA] SCK=%d MISO=%d MOSI=%d "
        "NSS=%d RST=%d DIO0=%d\n",

        Config::LORA_SCK,

        Config::LORA_MISO,

        Config::LORA_MOSI,

        Config::LORA_NSS,

        Config::LORA_RST,

        Config::LORA_DIO0
    );

    // ----------------------------------------------
    // INICIALIZACAO I2C
    // ----------------------------------------------

    Wire.begin(
        Config::I2C_SDA,
        Config::I2C_SCL
    );

    Wire.setClock(
        Config::I2C_CLOCK
    );

    scanI2C();

    // ----------------------------------------------
    // INICIALIZACAO MPU6050
    // ----------------------------------------------

    if (!mpu.begin()) {

        while (true) {

            Serial.println(
                F("[ERRO] MPU6050 indisponivel.")
            );

            delay(2000);
        }
    }

    // ----------------------------------------------
    // BAROMETRO
    // ----------------------------------------------

    baro.begin();

    Serial.printf(
        "[BARO] Tipo=%s\n",

        baro.typeName()
    );

    updateEnvironment();

    // ----------------------------------------------
    // CALIBRACAO E BASELINE
    // ----------------------------------------------

    loadCalibration();

    profile.begin();

    // Preserva a sequencia persistente V8.1.

    sequence.begin("vib_seq81");

    // ----------------------------------------------
    // INICIALIZACAO LORA
    // ----------------------------------------------

    radioOnline =
        radio.begin();

    if (!radioOnline) {

        Serial.printf(
            "[ERRO] SX1276 - confira "
            "3V3/GND/SPI/NSS%d/RST%d/DIO0=%d\n",

            Config::LORA_NSS,

            Config::LORA_RST,

            Config::LORA_DIO0
        );

        Serial.println(
            F("[LORA] Modo local: medicoes continuam pelo USB.")
        );

    } else {

        txQueue =
            xQueueCreate(
                4,
                sizeof(
                    NgProto::VibrationPacket
                )
            );

        if (txQueue == nullptr) {

            radioOnline = false;

            Serial.println(
                F("[ERRO] Nao foi possivel criar fila LoRa.")
            );

        } else {

            const BaseType_t result =
                xTaskCreatePinnedToCore(
                    radioTask,

                    "lora_vib",

                    4096,

                    nullptr,

                    1,

                    nullptr,

                    0
                );

            if (result != pdPASS) {

                vQueueDelete(txQueue);

                txQueue = nullptr;

                radioOnline = false;

                Serial.println(
                    F("[ERRO] Falha ao iniciar tarefa LoRa.")
                );
            }
        }
    }

    nextReportAt =

        millis() +

        Config::REPORT_INTERVAL_MS +

        random(
            0,
            Config::REPORT_JITTER_MS + 1
        );

    Serial.printf(
        "[SYS] Heap livre=%lu bytes\n",

        (unsigned long)
        ESP.getFreeHeap()
    );

    Serial.println(
        F("[SYS] Inicializacao concluida.")
    );

    help();
}

// ======================================================
// LOOP PRINCIPAL
// ======================================================

void loop() {

    pollSerial();

    // ----------------------------------------------
    // MODO DE CALIBRACAO
    // ----------------------------------------------

    if (calibrationMode) {

        delay(20);

        return;
    }

    // ----------------------------------------------
    // MODO DE LEITURA BRUTA
    // ----------------------------------------------

    if (rawMode) {

        static uint32_t lastRaw = 0;

        if (
            millis() - lastRaw >= 500
        ) {

            lastRaw = millis();

            showRaw();
        }

        delay(5);

        return;
    }

    // ----------------------------------------------
    // AQUISICAO DA JANELA
    // ----------------------------------------------

    if (!capture()) {

        ++rejectedWindows;

        lastFrame =
            VibrationFrame{};

        lastStatus =
            NgProto::VIB_NO_BASELINE;

        Serial.printf(
            "[QUAL] Janela rejeitada | "
            "Fs=%.3f Hz | "
            "JitterMax=%lu us | "
            "SAT=%lu | "
            "Overruns=%lu | "
            "I2C total=%lu\n",

            captureQuality.effectiveFs,

            (unsigned long)
            captureQuality.maxJitterUs,

            (unsigned long)
            captureQuality.saturationCount,

            (unsigned long)
            captureQuality.overruns,

            (unsigned long)
            i2cErrors
        );

        delay(10);

        return;
    }

    // ----------------------------------------------
    // PROCESSAMENTO DIGITAL
    // ----------------------------------------------

    VibrationFrame f{};

    const int64_t processingStart =
        esp_timer_get_time();

    const bool analyzed =
        analyzer.analyze(
            sx,
            sy,
            sz,

            Config::FFT_SIZE,

            f
        );

    lastProcessingUs =
        uint32_t(
            esp_timer_get_time() -
            processingStart
        );

    if (
        !analyzed ||
        !f.valid
    ) {

        ++rejectedWindows;

        lastFrame =
            VibrationFrame{};

        lastStatus =
            NgProto::VIB_NO_BASELINE;

        Serial.println(
            F("[DSP] Janela numericamente invalida.")
        );

        delay(10);

        return;
    }

    ++validWindows;

    lastFrame = f;

    // ----------------------------------------------
    // APRENDIZADO DA BASELINE
    // ----------------------------------------------

    if (profile.isLearning()) {

        profile.observe(f);
    }

    lastStatus =
        profile.evaluate(f);

    // ----------------------------------------------
    // ATUALIZACAO AMBIENTAL PERIODICA
    // ----------------------------------------------

    static uint32_t lastEnv = 0;

    if (
        millis() - lastEnv >= 5000
    ) {

        lastEnv = millis();

        updateEnvironment();
    }

    // ----------------------------------------------
    // EXIBICAO DOS RESULTADOS
    // ----------------------------------------------

    if (csvMode) {

        printCsv(f);

    } else {

        printVibration(f);
    }

    // ----------------------------------------------
    // TRANSMISSAO LORA
    // ----------------------------------------------

    if (
        radioOnline &&
        txQueue != nullptr &&
        (int32_t)(
            millis() - nextReportAt
        ) >= 0
    ) {

        NgProto::VibrationPacket p =
            makePacket();

        if (
            xQueueSend(
                txQueue,
                &p,
                0
            ) != pdTRUE
        ) {

            ++queueDrops;

            Serial.println(
                F("[LORA] Fila cheia; resumo descartado.")
            );
        }

        nextReportAt =

            millis() +

            Config::REPORT_INTERVAL_MS +

            random(
                0,
                Config::REPORT_JITTER_MS + 1
            );
    }

    // Permite o escalonamento de outras tarefas
    // entre as janelas de aquisicao.

    delay(1);
}

