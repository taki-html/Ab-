# Arquitetura V7 — LoRa + MQTT

```text
INMP441 -> ESP32 NO RUIDO -> SX1276 )))
                                      \
                                       > SX1276 -> ESP32 GATEWAY -> Wi-Fi -> MQTT -> subscriber -> MySQL
                                      /
GY-86   -> ESP32 NO VIB   -> SX1276 )))
```

## Separação das grandezas

### Ruído
- dB(A) SLOW
- LAeq
- máximo dB(A)
- FFT / Hz
- dose e tempo de exposição
- indicação de proteção

### Vibração
- g e m/s²
- mm/s RMS estimado
- µm RMS estimado
- FFT / Hz
- 3 picos principais
- RPM estimado
- fator de crista
- baseline / condição

Não existe conversão de vibração para dB nesta arquitetura.

## Responsabilidade do gateway

O gateway não refaz FFT. Ele recebe indicadores já calculados, valida CRC, acrescenta qualidade do enlace LoRa (`RSSI`, `SNR`) e horário NTP, monta JSON e publica em tópicos MQTT separados.

## Confiabilidade

- CRC32 de aplicação;
- CRC do rádio LoRa habilitado;
- ACK com sequência;
- retransmissão com backoff aleatório;
- fila do gateway com 32 itens;
- mensagens duplicadas são reconhecidas e não reenfileiradas;
- banco usa `UNIQUE(node_id, seq)`.
