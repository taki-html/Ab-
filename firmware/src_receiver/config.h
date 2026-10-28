/**
 * ESP32 receptor — HTTP API local + encaminhamento ao backend PHP.
 */
#pragma once

#include <Arduino.h>

#ifndef HTTP_LISTEN_PORT
#define HTTP_LISTEN_PORT 80
#endif

/** Timeout na chamada ao PHP (ms). */
#ifndef PHP_HTTP_TIMEOUT_MS
#define PHP_HTTP_TIMEOUT_MS 15000
#endif

#ifndef NTP_SERVER
#define NTP_SERVER "pool.ntp.org"
#endif

#ifndef GMT_OFFSET_SEC
#define GMT_OFFSET_SEC (-3 * 3600)
#endif

#ifndef DAYLIGHT_OFFSET_SEC
#define DAYLIGHT_OFFSET_SEC 0
#endif

/** Tamanho máximo do corpo JSON aceito (bytes). */
#ifndef MAX_BODY_BYTES
#define MAX_BODY_BYTES 6144
#endif

/** Histórico de UUIDs recentes para deduplicação (memória). */
#ifndef DEDUP_RING_SIZE
#define DEDUP_RING_SIZE 48
#endif
