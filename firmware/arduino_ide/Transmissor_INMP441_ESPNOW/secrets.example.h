#pragma once

// Copie este arquivo para secrets.h antes de compilar.
// O transmissor NÃO precisa da senha do Wi-Fi: o SSID é usado apenas para
// descobrir automaticamente o canal de 2,4 GHz usado pelo receptor.

#define DEVICE_ID "TX_MAQUINA_01"
#define CHANNEL_DISCOVERY_SSID "Host_AB"

// Deve ser igual no transmissor e no receptor. Não é uma senha criptográfica;
// serve para separar redes NoiseGuard que estejam no mesmo canal.
#define ESPNOW_NETWORK_ID 0x4E475631u
