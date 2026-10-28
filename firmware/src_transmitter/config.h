/**
 * Parâmetros de captura e envio — transmissor KY-037.
 * Ajuste limiar conforme calibração (potenciômetro do KY-037 + valor aqui).
 */
#pragma once

#include <Arduino.h>

// Pino analógico KY-037 AO — usar apenas ADC1 (WiFi ativo inutiliza ADC2).
#ifndef KY037_AO_PIN
#define KY037_AO_PIN 34
#endif

// Opcional: DO do KY-037 para leitura digital de apoio (0 = desabilitado).
#ifndef KY037_DO_PIN
#define KY037_DO_PIN -1
#endif

/**
 * Limiar de INÍCIO de evento (0..4095 em ESP32 com attenuation 11dB).
 * Abaixo = silêncio relativo; acima = "som presente".
 * Combine com o trimpot do módulo para sensibilidade física.
 */
#ifndef THRESHOLD_ADC_START
#define THRESHOLD_ADC_START 1200
#endif

/**
 * Limiar de FIM / silêncio: pode ser igual ou um pouco menor que START
 * (histerese reduz oscilações na borda).
 */
#ifndef THRESHOLD_ADC_END
#define THRESHOLD_ADC_END 1000
#endif

/** Intervalo entre amostras durante monitoramento (ms). */
#ifndef SAMPLE_INTERVAL_MS
#define SAMPLE_INTERVAL_MS 40
#endif

/**
 * Tempo contínuo abaixo de THRESHOLD_ADC_END para encerrar o evento (ms).
 */
#ifndef SILENCE_DURATION_MS
#define SILENCE_DURATION_MS 600
#endif

/**
 * Amostras consecutivas acima de THRESHOLD_ADC_START para confirmar início
 * (filtra picos espúrios / ruído elétrico breve).
 */
#ifndef DEBOUNCE_START_SAMPLES
#define DEBOUNCE_START_SAMPLES 4
#endif

/** Duração mínima do evento para ser válido (descarta falsos disparos). */
#ifndef MIN_EVENT_DURATION_MS
#define MIN_EVENT_DURATION_MS 200
#endif

/** Timeout HTTP de envio para o receptor (ms). */
#ifndef HTTP_POST_TIMEOUT_MS
#define HTTP_POST_TIMEOUT_MS 12000
#endif

/** Tentativas de envio antes de desistir (fila RAM reterá se implementada no loop). */
#ifndef HTTP_SEND_RETRIES
#define HTTP_SEND_RETRIES 5
#endif

/** Backoff inicial entre retentativas (ms). */
#ifndef HTTP_RETRY_BACKOFF_MS
#define HTTP_RETRY_BACKOFF_MS 800
#endif

/** NTP (ajuste fuso em secondsFromGMT). */
#ifndef NTP_SERVER
#define NTP_SERVER "pool.ntp.org"
#endif

#ifndef GMT_OFFSET_SEC
#define GMT_OFFSET_SEC (-3 * 3600)  // Ex.: Brasília
#endif

#ifndef DAYLIGHT_OFFSET_SEC
#define DAYLIGHT_OFFSET_SEC 0
#endif

/**
 * Calibração opcional: estimativa de dB a partir do ADC.
 * O KY-037 NÃO mede SPL absoluto; estes coeficientes vêm de calibração externa
 * (ex.: comparar média ADC com sonômetro em um ponto).
 *
 * Forma linear: dB_est = ADC_MEAN * DB_LINEAR_SLOPE + DB_LINEAR_OFFSET
 * Deixe slope 0 para não enviar dB estimado.
 */
#ifndef DB_LINEAR_SLOPE
#define DB_LINEAR_SLOPE 0.0f
#endif

#ifndef DB_LINEAR_OFFSET
#define DB_LINEAR_OFFSET 0.0f
#endif
