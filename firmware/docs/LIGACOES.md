# Ligações elétricas — V8.1 MQTT

> Todos os módulos devem compartilhar **GND comum**. Os SX1276 deste projeto trabalham em **3,3 V**. Conecte a antena 915 MHz antes de transmitir.

## Padrão LoRa adotado nos 3 ESP32

O `NSS/CS` usa **GPIO13**. O GPIO5 é pino de *strapping* do ESP32; usar GPIO13 evita que o rádio externo interfira na configuração de boot.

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
| VCC | **3V3 preferencialmente**; se o backpack exigir 5 V, use level shifter no I2C |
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

- `0x68` ou `0x69` — MPU6050: aceleração/vibração;
- `0x77` ou `0x76` — barômetro. O driver identifica **MS5611** ou **BMP180/BMP085**;
- o magnetômetro não é usado nesta versão e pode não aparecer no scanner sem configurar bypass no MPU6050.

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


## Observação importante sobre LCD I2C

O ESP32 **não é tolerante a 5 V nos GPIO**. Muitos backpacks I2C do LCD têm pull-ups de SDA/SCL para a própria alimentação. Por isso, prefira alimentar o backpack em 3,3 V quando ele funcionar corretamente; se precisar de 5 V, use conversor de nível lógico ou ajuste os pull-ups para 3,3 V.
