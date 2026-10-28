# Arquitetura NoiseGuard V3

## 1. Visão geral

A V3 substitui o HTTP local entre os ESP32 por **ESP-NOW**. O Wi-Fi passa a ser responsabilidade apenas do receptor/gateway.

```mermaid
flowchart LR
  MIC[INMP441 I2S] --> TX[ESP32 TX]
  TX -->|ESP-NOW + CRC + ACK| RX[ESP32 RX / Gateway]
  RX -->|HTTPS JSON| PHP[ingest.php]
  PHP --> DB[(MySQL)]
```

### Transmissor

- não precisa de IP;
- não precisa da senha do Wi-Fi;
- lê o INMP441 em 16 kHz / slot 32 bits;
- remove DC da janela e calcula RMS;
- detecta evento com histerese `START/END`;
- guarda eventos em fila enquanto o receptor estiver indisponível;
- transmite por ESP-NOW e só retira logicamente o evento após ACK;
- recebe hora Unix do receptor.

### Receptor

- conecta ao AP/hotspot e pode usar IP fixo;
- ESP-NOW usa o mesmo canal 2.4 GHz do Wi-Fi STA;
- valida dois níveis de CRC;
- enfileira evento e envia ACK ao TX;
- uma tarefa separada faz HTTPS para o PHP com retry exponencial;
- NTP é obtido no RX e repassado ao TX.

## 2. Canal ESP-NOW + Wi-Fi

No ESP32, ESP-NOW e Wi-Fi STA compartilham o rádio. O RX está no canal do AP. O TX procura `CHANNEL_DISCOVERY_SSID`, descobre esse canal e configura o rádio sem entrar na rede.

Se o AP mudar de canal e os ACKs pararem, o TX faz uma nova varredura em uma tarefa de rede; a leitura I2S continua no `loop()`.

## 3. Pacotes

A V3 usa pacote binário entre ESP32s, não JSON. Isso reduz tamanho e processamento.

Tipos:

- `Event`: evento acústico;
- `Ack`: confirmação `Queued`, `Duplicate`, `QueueFull` ou `Invalid`;
- `TimeRequest`: TX solicita horário;
- `TimeSync`: RX responde Unix time.

Cada pacote contém `MAGIC`, versão, `network_id` e `packet_crc32`. O evento contém adicionalmente `event_crc32`, calculado sobre os mesmos campos lógicos usados pelo backend.

## 4. Contrato RX → PHP

O receptor converte o pacote para JSON. Para não quebrar integrações antigas:

- `adc_min` = `rms_min`;
- `adc_max` = `rms_max`;
- `adc_mean` = `rms_mean`.

A V3 acrescenta:

```json
{
  "schema_version": 3,
  "sensor": "INMP441",
  "transport": "ESP-NOW",
  "radio_rssi_dbm": -61
}
```

Também permanecem `event_uuid`, `event_seq`, `tx_boot_id`, tempos, duração, `sample_count` e `integrity_crc32`.

## 5. Detecção do evento

### Início

`THRESHOLD_RMS_START` precisa ser excedido por `DEBOUNCE_START_SAMPLES`. A V3 preserva o instante da **primeira** amostra do debounce como início lógico do evento.

### Fim

Quando RMS cai abaixo de `THRESHOLD_RMS_END`, inicia-se a confirmação de silêncio. O evento só é fechado após `SILENCE_DURATION_MS`, porém `duration_ms` e `unix_end` usam o **último som válido**. Assim os 600 ms de confirmação não inflam artificialmente a duração.

### RMS

Para cada janela:

1. amostras I2S são convertidas do slot de 32 bits para aproximadamente 24 bits úteis;
2. calcula-se a média da janela;
3. subtrai-se essa média para remover componente DC;
4. calcula-se `sqrt(mean(x²))`.

## 6. Calibração para dB

RMS é relativo até calibração. A V3 usa a forma:

\[
L_{dB}=A\log_{10}(RMS)+B
\]

Use um sonômetro de referência em pelo menos dois pontos para obter `A` e `B`. Até isso ser feito, mantenha `DB_CALIBRATION_ENABLED=false`.

## 7. Filas e confiabilidade

### TX

Fila RAM com 32 eventos. HTTP não existe no TX, portanto uma queda de Internet não bloqueia o sensor.

### RX

Fila RAM com 32 eventos para o PHP. O ACK ao TX significa **“evento validado e colocado na fila do gateway”**, não “gravado definitivamente no MySQL”. O backend também deduplica por `event_uuid`.

### Limitação atual

As filas ainda são RAM. Uma queda de energia pode perder eventos que estavam pendentes. Próxima evolução recomendada: fila persistente em LittleFS/NVS no RX (e, se necessário, no TX).

## 8. Endereçamento

- TX: **sem IP obrigatório**.
- RX: IP fixo sugerido no protótipo `192.168.137.119`.
- Gateway sugerido: `192.168.137.1`.

Se não estiver usando a rede `192.168.137.0/24`, altere `secrets.h` do RX ou defina `USE_STATIC_IP 0`.

## 9. Banco

Os nomes `adc_*` são históricos e continuam no banco, mas a V3 armazena RMS do INMP441. As colunas passaram para `BIGINT UNSIGNED` para não limitar os valores ao ADC 0–4095 do KY-037.

Para banco já existente, execute `backend/sql/migration_v3_espnow_inmp441.sql`.

## 10. Segurança

- `secrets.h` e `backend/php/config.php` não devem ser versionados;
- use `secrets.example.h` / `config.example.php` como modelos;
- versões antigas chegaram a rastrear `secrets.h`, portanto senhas/tokens antigos devem ser rotacionados;
- `ALLOW_INSECURE_TLS=1` existe para prototipagem. Produção deve usar CA válida e `ALLOW_INSECURE_TLS=0`.

## 11. Legado

PlatformIO, KY-037 e HTTP TX→RX são mantidos para referência/rollback, mas não devem ser usados como base de novos recursos. A fonte oficial de prototipagem V3 está em `arduino_ide/*_ESPNOW/`.
