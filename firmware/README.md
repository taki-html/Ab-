# Projeto ESP32 — LoRa + Ruído + Vibração + MQTT (V8.1)

Arquitetura consolidada com **3 ESP32 + 3 transceptores SX1276 915 MHz**. A V8.1 é uma revisão de confiabilidade da V8: não muda FFT/sensores, mas corrige identificação de reinicializações, jornada de ruído, persistência de dose/LAeq, deduplicação e status MQTT.

## Nós

### 1. Ruído ocupacional
**ESP32 + INMP441 + LCD + SX1276**

Calcula FFT, frequência dominante, ponderação A, SLOW, LAeq, máximo e dose NR-15. A parte de segurança só é válida depois da calibração contra instrumento de referência.

Comandos úteis:

```text
CAL P1 70.0
CAL P2 90.0
CAL SAVE
CAL SHOW
SHIFT SHOW
SHIFT RESET
```

Na V8.1, o reset normal da jornada é **automático**: o gateway calcula o `shift_id` pelo NTP e o envia no ACK LoRa. `SHIFT RESET` fica apenas como comando manual de manutenção.

O nó grava um checkpoint da jornada a cada 5 minutos em `Preferences`. Se reiniciar dentro do mesmo turno, restaura dose/LAeq; se o gateway informar outro `shift_id`, inicia uma nova jornada.

### 2. Vibração / condição da máquina
**ESP32 DevKit V1 30 pinos + GY-86 + SX1276**

MPU6050 para aceleração X/Y/Z, FFT de 1024 pontos a 1 kHz, picos em Hz, RMS, fator de crista, velocidade RMS estimada e deslocamento RMS estimado. O nó de vibração não usa dB.

### 3. Gateway
**ESP32 + SX1276 + Wi-Fi**

Recebe pacotes LoRa, valida protocolo/CRC, deduplica por `source + boot_id + seq`, adiciona RSSI/SNR/timestamp, envia ACK e publica JSON em MQTT QoS 1.

Tópicos:

```text
fabrica/area/01/ruido
fabrica/maquina/01/vibracao
fabrica/gateway/01/status
```

O status do gateway usa **Last Will retained** para `online:false` e a publicação normal de `online:true` também é retained.

## Identificação de pacote — V8.1

Cada boot gera um `boot_id` aleatório de 64 bits. A identidade lógica de uma medição é:

```text
device_id + boot_id + seq
```

Assim, apagar a NVS/flash e reiniciar `seq` em 1 não mistura a medição nova com uma linha antiga.

O firmware V8.1 usa **protocolo/schema 9** porque o layout binário mudou. Todos os três ESPs precisam estar na mesma versão.

## Jornada automática

Configuração atual do gateway, em horário local UTC-3:

```text
Turno 1: 06:00–14:00
Turno 2: 14:00–22:00
Turno 3: 22:00–06:00
```

O identificador é `YYYYMMDDT`, por exemplo `202610311` para turno 1 de 31/10/2026.

Quando o primeiro pacote de ruído chega com um turno diferente do gateway, esse pacote não é gravado: o gateway responde com o novo `shift_id`; o nó zera dose/LAeq e o próximo pacote já pertence corretamente à nova jornada.

## LoRa

```text
Frequência : 915 MHz
SF         : 7
BW         : 125 kHz
CR         : 4/5
Sync word  : 0x12
TX power   : 14 dBm
```

| SX1276 | ESP32 |
|---|---:|
| VCC | 3V3 |
| GND | GND |
| SCK | GPIO18 |
| MISO | GPIO19 |
| MOSI | GPIO23 |
| NSS/CS | GPIO13 |
| RESET | GPIO14 |
| DIO0 | GPIO27 |

## MQTT e banco

O MQTT de laboratório continua em porta 1883 sem TLS. TLS continua sendo uma melhoria para implantação externa; ele não se aplica ao enlace LoRa.

Crie uma base nova com:

```text
backend/sql/schema_multisensor_v81_mqtt.sql
```

Se já existe uma base V8, aplique:

```text
backend/sql/migration_v8_to_v81.sql
```

O subscriber usa `manual_ack=True`: só confirma QoS1 ao broker depois do `COMMIT`. O banco usa `INSERT` puro. Uma redelivery do mesmo pacote gera duplicidade em `device_id + boot_id + seq`, é ignorada e então recebe ACK; nenhuma linha antiga é atualizada.

## Limitações importantes

- INMP441 + ESP32 é protótipo de monitoramento, não dosímetro/sonômetro certificado.
- MPU6050 é adequado para protótipo e tendência, não substitui analisador industrial de banda larga.
- A fila do gateway ainda está em RAM; queda de energia do gateway antes da publicação MQTT pode perder itens pendentes.
- O checkpoint de jornada é feito a cada 5 min: uma queda brusca pode perder no máximo aproximadamente o intervalo desde o último checkpoint.
