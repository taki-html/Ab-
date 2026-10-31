# Arquitetura V8.1 — LoRa + MQTT QoS 1

```text
INMP441 -> ESP32 RUIDO -> SX1276 )))
                                   \
                                    > SX1276 -> ESP32 GATEWAY -> Wi-Fi -> MQTT QoS1 -> subscriber -> MySQL
                                   /
GY-86   -> ESP32 VIB   -> SX1276 )))
```

## Confiabilidade V8.1

1. Cada ESP gera `boot_id` de 64 bits ao iniciar.
2. O protocolo binário usa `boot_id + seq` no ACK e na deduplicação.
3. O gateway deduplica por `source + boot_id + seq`.
4. O banco usa `UNIQUE(device_id, boot_id, seq)` e `INSERT` puro.
5. Redelivery MQTT QoS1 do mesmo pacote é tratada como duplicata idempotente, sem atualizar uma linha antiga.
6. Sync word LoRa permanece `0x12` para a rede ponto-a-ponto privada.
7. Gateway usa Last Will retained `online:false` e status normal retained `online:true`.

## Jornada de ruído

O gateway é a autoridade de horário porque possui NTP. Ele calcula o turno e envia `current_shift_id` em todo ACK.

O nó de ruído compara o turno recebido com o turno salvo:

```text
igual     -> continua a mesma dose/LAeq
diferente -> zera dose/LAeq/máximo e salva o novo turno
```

O estado matemático necessário para LAeq/dose é salvo em NVS a cada 5 minutos. Um reboot no mesmo turno restaura o checkpoint.

Se o gateway detectar que o pacote ainda carrega o turno anterior, ele não envia esse pacote para o MQTT; apenas responde com o novo `shift_id`. O próximo pacote já sai com a jornada correta.

## Semântica do ACK

ACK LoRa significa: pacote válido e, quando aplicável, aceito na fila do gateway; em ressincronização de turno, o ACK serve para entregar o novo `shift_id`. Ele não significa que o MySQL já gravou.

A confirmação até o banco é separada: MQTT QoS1 + subscriber com ACK somente depois do COMMIT.
