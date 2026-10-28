#pragma once

// Copie este arquivo para secrets.h antes de compilar.

#define WIFI_SSID "SUA_REDE_WIFI"
#define WIFI_PASS "SUA_SENHA_WIFI"

#define PHP_INGEST_URL "https://seu-servidor.com/ingest.php"
#define PHP_API_TOKEN "troque-por-um-token-forte"

// Deve ser igual no transmissor e no receptor.
#define ESPNOW_NETWORK_ID 0x4E475631u

// IP fixo do receptor na rede Host_AB.
#define USE_STATIC_IP 1
#define RX_IP_OCTET_1 192
#define RX_IP_OCTET_2 168
#define RX_IP_OCTET_3 137
#define RX_IP_OCTET_4 119
#define GW_IP_OCTET_1 192
#define GW_IP_OCTET_2 168
#define GW_IP_OCTET_3 137
#define GW_IP_OCTET_4 1

// Para protótipo pode ficar 1. Em produção, prefira configurar CA e deixar 0.
#define ALLOW_INSECURE_TLS 1
#define PHP_ROOT_CA ""
