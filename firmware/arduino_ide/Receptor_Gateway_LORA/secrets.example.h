#pragma once
// Copie para secrets.h (não vai para o git) e escolha UM dos blocos de MQTT abaixo.
#define WIFI_SSID "Host_AB"
#define WIFI_PASS "SUA_SENHA_SE_HOUVER"

// Laptop (laboratório): broker no laptop do hotspot, sem senha.
#define MQTT_BROKER "192.168.137.1"
#define MQTT_PORT 1883
#define MQTT_USER ""
#define MQTT_PASS ""

// Servidor online (VM da Oracle): comente o bloco de cima e use este,
// com o IP e a senha que o deploy/setup.sh imprime. O hotspot precisa ter internet.
// #define MQTT_BROKER "IP_DA_VM"
// #define MQTT_PORT 1883
// #define MQTT_USER "gateway"
// #define MQTT_PASS "SENHA_DO_SETUP"
