# Nó de campo (ESP32 + ADXL345 + LoRa)

Ainda não implementado. Entra na etapa 6 do plano.

**Contrato que o firmware precisa cumprir**

- Amostra `N = 64` leituras do eixo Z do ADXL345 a `fs = 800 Hz` (ODR nativa).
- Empacota como 64 × `int16` = 128 bytes, cabe em um frame LoRa.
- Transmite a cada 10 s.
- Fica ~2 s em RX depois de cada transmissão para ouvir comando.
- Ao receber comando, liga/desliga a amostragem e reflete o estado no
  próximo pacote.

Bibliotecas: `LoRa` (Sandeep Mistry) e `Adafruit_ADXL345`. Sem WiFi, sem MQTT.
