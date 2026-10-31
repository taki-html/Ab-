# MQTT — teste rápido

## Broker local no computador do hotspot

O gateway está configurado por padrão para:

```text
MQTT broker: 192.168.137.1
Porta: 1883
```

Isso pressupõe que o broker MQTT esteja rodando no computador que cria o hotspot `Host_AB`.

## Tópicos

```text
fabrica/area/01/ruido
fabrica/maquina/01/vibracao
fabrica/gateway/01/status
```

Para observar tudo com Mosquitto:

```bash
mosquitto_sub -h 127.0.0.1 -t "fabrica/#" -v
```

## O que deve aparecer no Serial do gateway

Ruído:

```text
========== RX RUIDO ==========
Area      : 1 | Node 1
Som       : 91.7 dB(A) | LAeq 89.4 | Max 94.8
FFT       : 843.7 Hz | Dose NR15 42.80%
LoRa      : RSSI -71 dBm | SNR 8.7 dB
...
[MQTT] OK QoS1 | fabrica/area/01/ruido
```

Vibração:

```text
======== RX VIBRACAO =========
Maquina   : 1 | Node 2
RMS       : 0.0840 g
Velocidade: 2.63 mm/s | Deslocamento: 28.40 um
FFT       : 29.30 / 58.60 / 117.20 Hz
Condicao  : NORMAL
LoRa      : RSSI -67 dBm | SNR 9.2 dB
...
[MQTT] OK QoS1 | fabrica/maquina/01/vibracao
```

## Banco

O processo `backend/mqtt/mqtt_to_mysql.py` assina `fabrica/#`, ignora o tópico de status e grava somente mensagens `NOISE` e `VIBRATION`.


## Confirmação até o banco

No subscriber V8.1, uma mensagem QoS1 válida não recebe PUBACK imediatamente. O ACK MQTT é enviado somente depois do `COMMIT` no MySQL. Se o banco estiver temporariamente fora, o worker continua tentando e o broker pode redeliver; a chave única `(device_id, boot_id, seq)` evita duplicação lógica sem atualizar linhas antigas.

## Segurança de rede

A porta 1883 sem TLS é apropriada para o laboratório/rede local isolada. Em implantação real, use autenticação e TLS (normalmente 8883) e regras de firewall.
