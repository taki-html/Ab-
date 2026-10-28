# Projeto ESP32 — LoRa + Ruído + Vibração + MQTT (V7)

Versão consolidada para entrega/GitHub com **3 ESP32 + 3 SX1276 915 MHz**.

## Arquitetura

### Nó 1 — Ruído ocupacional
**ESP32 + INMP441 + LCD + SX1276**

Processa localmente:
- áudio digital I2S;
- FFT e frequência dominante em Hz;
- ponderação A;
- nível `dB(A) SLOW`;
- `LAeq` da jornada;
- máximo em dB(A);
- dose/tempo de exposição configurados conforme a lógica NR-15 do projeto;
- indicação de atenuação mínima e comparação com NRRsf cadastrado;
- bandas espectrais.

O nó de ruído é o único que trabalha com **dB(A)**.

### Nó 2 — Vibração/condição da máquina
**ESP32 DevKit V1 30 pinos + GY-86 + SX1276**

Usa o MPU6050 para:
- aceleração X/Y/Z em `g`;
- aceleração vetorial em `m/s²`;
- FFT de 1024 pontos a 1 kHz;
- três principais picos de frequência;
- velocidade RMS estimada em `mm/s`;
- deslocamento RMS estimado em `µm`, obtido no domínio da frequência;
- fator de crista;
- RPM estimado a partir do pico dominante;
- energia por faixas de frequência;
- comparação com baseline da máquina saudável.

Usa o BMP180/BMP085 do GY-86 para temperatura e pressão ambiente.

**Este nó não calcula nem transmite dB.**

### Nó 3 — Gateway
**ESP32 + SX1276 + Wi-Fi**

- recebe os dois tipos de pacote LoRa;
- valida versão e CRC32;
- diferencia `NOISE` e `VIBRATION`;
- adiciona `RSSI`, `SNR` e timestamp NTP;
- responde ACK ao transmissor;
- gera JSON específico para cada sensor;
- publica via MQTT;
- mantém `/health` em `192.168.137.119`.

## MQTT

Tópicos padrão:

```text
fabrica/ambiente/ruido/01
fabrica/maquina/01/vibracao
fabrica/gateway/01/status
```

Para o teste local, o `secrets.h` do gateway aponta o broker para `192.168.137.1:1883`, que corresponde ao computador do hotspot `Host_AB` na topologia atual. É necessário ter um broker MQTT, por exemplo Mosquitto, rodando nesse computador.

Dados MQTT são persistidos no MySQL pelo subscriber:

```text
backend/mqtt/mqtt_to_mysql.py
```

## Pinagem SX1276 — todos os ESP32

| SX1276 | ESP32 |
|---|---:|
| VCC | 3V3 |
| GND | GND |
| SCK | GPIO18 |
| MISO | GPIO19 |
| MOSI | GPIO23 |
| NSS/CS | GPIO13 |
| RST | GPIO14 |
| DIO0 | GPIO27 |

Use antena adequada em cada SX1276 antes dos testes de transmissão.

## INMP441 — nó de ruído

| INMP441 | ESP32 |
|---|---:|
| VDD | 3V3 |
| GND | GND |
| L/R | GND |
| WS | GPIO25 |
| SCK | GPIO26 |
| SD | GPIO33 |

LCD I2C: SDA=21, SCL=22.

## GY-86 — ESP32 de 30 pinos

| GY-86 | ESP32 |
|---|---:|
| VCC | 3V3 |
| GND | GND |
| SDA | GPIO21 |
| SCL | GPIO22 |

Scanner I2C procura normalmente `0x68` (MPU6050), `0x77` (BMP180/BMP085) e `0x1E` (magnetômetro, quando presente).

## Baseline de vibração

Com a máquina conhecida como saudável:

```text
BASE START
```

Mantenha a máquina em regime normal e depois:

```text
BASE SAVE
```

O ESP grava em `Preferences/NVS` médias/desvios de velocidade, deslocamento, frequência dominante e perfil espectral. Os estados são `SEM_BASELINE`, `NORMAL`, `ATENCAO` e `ANOMALIA`.

## Calibração de ruído

Use um sonômetro de referência ao lado do INMP441:

```text
CAL P1 70.0
CAL P2 90.0
CAL SAVE
```

A referência de datasheet é apenas provisória até essa calibração física.

## Banco via MQTT

1. Execute `backend/sql/schema_multisensor_v7_mqtt.sql`.
2. Em `backend/mqtt`, copie `.env.example` para `.env` e configure MQTT/MySQL.
3. Instale dependências:

```bash
pip install -r requirements.txt
```

4. Rode:

```bash
python mqtt_to_mysql.py
```

Cada `node_id + seq` é único no banco, evitando duplicação por retransmissão.

## Ordem de teste

1. Gateway + SX1276: confirmar `LoRa 915 MHz OK`.
2. Broker MQTT no computador: confirmar gateway conectado.
3. Nó de ruído: confirmar `ACK`, dB(A), LAeq e Hz.
4. Nó de vibração: confirmar scanner I2C, FFT, mm/s, µm, Hz e ACK.
5. Confirmar no gateway `MQTT: OK` e no subscriber `[DB] OK`.

Veja também `docs/ARQUITETURA_V7_LORA_MQTT.md`, `docs/LIGACOES.md`, `docs/BIBLIOTECAS_ARDUINO.md` e `docs/GITHUB_SUBIDA.md`.
