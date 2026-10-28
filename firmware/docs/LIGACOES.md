# Ligações elétricas — V7 MQTT

> Todos os módulos devem compartilhar **GND comum**. Os SX1276 deste projeto trabalham em **3,3 V**. Conecte a antena 915 MHz antes de transmitir.

## Padrão LoRa adotado nos 3 ESP32

O `NSS/CS` foi movido de GPIO5 para **GPIO13**. O GPIO5 é pino de *strapping* do ESP32; embora seja muito usado como SS, evitar esse pino reduz o risco de problemas de boot provocados por módulos externos.

| SX1276 | ESP32 |
|---|---:|
| VCC | 3V3 |
| GND | GND |
| SCK | GPIO18 |
| MISO | GPIO19 |
| MOSI | GPIO23 |
| NSS / CS | **GPIO13** |
| RESET | GPIO14 |
| DIO0 | GPIO27 |
| ANT | antena 915 MHz |

---

## ESP32 #1 — Ruído ocupacional: INMP441 + LCD + SX1276

### INMP441

| INMP441 | ESP32 |
|---|---:|
| VDD | 3V3 |
| GND | GND |
| L/R | GND (canal esquerdo) |
| WS / LRCL | GPIO25 |
| SCK / BCLK | GPIO26 |
| SD / DOUT | GPIO33 |

### LCD 16x2 I2C

| LCD | ESP32 |
|---|---:|
| VCC | 5V ou 3V3 conforme o módulo |
| GND | GND |
| SDA | GPIO21 |
| SCL | GPIO22 |

O LoRa usa GPIO18/19/23/13/14/27 conforme a tabela padrão acima.

---

## ESP32 #2 — DevKit V1 30 pinos: GY-86 + SX1276

Este é o ESP32 mostrado na foto do projeto. O código foi ajustado especificamente para os GPIO que estão expostos nessa placa de 30 pinos.

### GY-86

| GY-86 | ESP32 30 pinos |
|---|---:|
| VCC / VCC_IN | **3V3** |
| GND | GND |
| SDA | GPIO21 (D21) |
| SCL | GPIO22 (D22) |

No mesmo barramento I2C o firmware procura:

- `0x68` — MPU6050: aceleração/vibração;
- `0x77` — BMP180/BMP085: pressão e temperatura ambiente;
- `0x1E` — magnetômetro, apenas detectado nesta versao.

### SX1276 no ESP32 30 pinos

| SX1276 | Pino impresso na placa |
|---|---:|
| SCK | D18 |
| MISO | D19 |
| MOSI | D23 |
| NSS / CS | **D13** |
| RESET | D14 |
| DIO0 | D27 |
| VCC | 3V3 |
| GND | GND |

Não existe conflito entre I2C do GY-86 e SPI do LoRa.

---

## ESP32 #3 — Gateway LoRa + Wi-Fi

O SX1276 usa exatamente o mesmo mapa SPI acima. O Wi-Fi é interno ao ESP32 e não consome GPIO externo.

IP fixo atual do gateway: `192.168.137.119` na rede `Host_AB`, gateway `192.168.137.1`.

## Cuidados de alimentação

- Não ligue o SX1276 em 5 V.
- Para protótipo, a saída 3V3 do DevKit normalmente pode alimentar o conjunto, mas se houver reinício/brownout durante TX, use regulador 3,3 V adequado e mantenha GND comum.
- Evite fios longos no SPI e no I2C.
- O GY-86 deve ser fixado rigidamente na máquina para a FFT de vibração ter significado; fita solta/espuma altera a medição.
