#pragma once
#include <Arduino.h>
#include "secrets.h"

namespace Config {
static constexpr uint8_t NODE_ID=100;
static constexpr char GATEWAY_ID[]="GATEWAY_01";
static constexpr char FIRMWARE_VERSION[]="8.1.0";

// LoRa SX1276
static constexpr long LORA_FREQUENCY_HZ=915000000L;
static constexpr int LORA_SCK=18,LORA_MISO=19,LORA_MOSI=23,LORA_NSS=13,LORA_RST=14,LORA_DIO0=27;
static constexpr int LORA_TX_POWER_DBM=14,LORA_SF=7,LORA_CR_DENOM=5;
static constexpr long LORA_BW=125000L;
static constexpr uint8_t LORA_SYNC_WORD=0x12; // rede LoRa privada ponto-a-ponto

// Wi-Fi com IP fixo
static constexpr uint8_t IP1=192,IP2=168,IP3=137,IP4=119;
static constexpr uint8_t GW1=192,GW2=168,GW3=137,GW4=1;
static constexpr uint32_t WIFI_RETRY_MS=5000;

// MQTT
static constexpr bool MQTT_ENABLE=true;
static constexpr uint16_t MQTT_KEEPALIVE_SECONDS=30;
static constexpr uint16_t MQTT_TIMEOUT_MS=1500;
static constexpr uint8_t MQTT_QOS=1;
static constexpr uint32_t MQTT_RECONNECT_MS=3000;
static constexpr char TOPIC_NOISE_PREFIX[]="fabrica/area";
static constexpr char TOPIC_VIBRATION_PREFIX[]="fabrica/maquina";
static constexpr char TOPIC_GATEWAY_STATUS[]="fabrica/gateway/01/status";
static constexpr uint32_t STATUS_INTERVAL_MS=30000;

// Jornada ocupacional (horario local fixo UTC-3).
// Turno 1: 06:00-14:00 | Turno 2: 14:00-22:00 | Turno 3: 22:00-06:00.
static constexpr int32_t SHIFT_LOCAL_UTC_OFFSET_SECONDS=-3*3600;
static constexpr uint8_t SHIFT_1_START_H=6;
static constexpr uint8_t SHIFT_2_START_H=14;
static constexpr uint8_t SHIFT_3_START_H=22;

static_assert(LORA_SCK!=LORA_MISO && LORA_SCK!=LORA_MOSI && LORA_SCK!=LORA_NSS, "Conflito pinos LoRa");
static_assert(LORA_NSS!=LORA_RST && LORA_NSS!=LORA_DIO0, "Conflito pinos LoRa");
}
