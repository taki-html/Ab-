# Revisão V8 — auditoria de hardware, LoRa, FFT, MQTT e banco

## Correções aplicadas após a auditoria

1. Mantido o SX1276 em 915 MHz com SPI: SCK 18, MISO 19, MOSI 23, NSS 13, RST 14 e DIO0 27.
2. Confirmado o ESP32 DevKit V1 de 30 pinos do nó GY-86; os GPIO usados estão expostos e não conflitam com I2C 21/22.
3. O GY-86 não assume mais BMP180: o driver autodetecta MS5611 ou BMP180/BMP085 em 0x77/0x76.
4. O MPU6050 autodetecta 0x68/0x69, usa ±8 g, 1 kHz e DLPF ~184 Hz.
5. Corrigida a normalização espectral da vibração; velocidade/deslocamento agora vêm da potência FFT unilateral corrigida pela janela Hann, sem escalar a faixa 5–180 Hz para o RMS total.
6. Baseline de vibração passou para formato V8 (`vib_base8`) para não reutilizar perfil calculado com a escala antiga.
7. O nó de ruído mantém leitura indicativa antes da calibração, mas NR-15/EPI ficam `safety_valid=false` até `CAL SAVE`.
8. Captura de ponto de calibração usa média energética de ~2 s, não uma única janela de 64 ms.
9. Protocolo LoRa passou para V8, sync word privado 0x12 e ACK valida também a origem do gateway.
10. Na V8.1, a deduplicação do gateway é `source + boot_id + seq`, evitando colisão após reinicialização/limpeza de NVS.
11. Sequência persistente foi endurecida para não voltar para faixa antiga após falha temporária da NVS.
12. Gateway passou de PubSubClient/QoS0 para `MQTT by Joel Gaehwiler (256dpi)` com QoS1 e Last Will.
13. JSON agora é gerado com ArduinoJson: booleanos são booleanos reais e dados indisponíveis usam `null`.
14. NTP volta a ser solicitado quando o Wi-Fi reconecta, evitando timestamp permanentemente zero depois de boot offline.
15. Subscriber MQTT usa Paho atual, valida schema/tópico/tipos e só envia PUBACK depois do COMMIT no MySQL.
16. Banco V8 inclui flags `timestamp_valid`, `calibration_valid`, `safety_valid`, `environment_valid` e `packet_crc_valid`.

## O que ainda depende de teste físico

- inicialização real dos três SX1276;
- frequência real do módulo comprado (precisa ser versão 915 MHz/SX1276);
- leitura I2S do INMP441 no seu exemplar;
- endereços/variante exata do seu GY-86;
- alcance/RSSI/SNR no ambiente da fábrica;
- calibração do dB(A) contra instrumento de referência;
- comparação de vibração/deslocamento contra instrumento de referência;
- broker/firewall/rede local reais.

A revisão reduz riscos de lógica e integração, mas não substitui a compilação no Arduino IDE nem a validação em bancada.
