# V8.1 — correções de confiabilidade

## Problemas corrigidos

### 1. Reinício de `seq` após apagar flash
Antes: chave `(node_id, seq)` e `ON DUPLICATE KEY UPDATE` podiam misturar uma inicialização nova com uma linha antiga.

Agora:
- `boot_id` aleatório de 64 bits em cada boot;
- ACK valida `acked_boot_id + seq + tipo`;
- gateway deduplica por `source + boot_id + seq`;
- JSON publica `boot_id` como hexadecimal de 16 caracteres;
- MySQL usa `UNIQUE(device_id, boot_id, seq)`;
- subscriber usa `INSERT` puro; erro 1062 significa redelivery do mesmo pacote e não atualiza a linha.

### 2. Dose/LAeq não reiniciavam automaticamente por jornada
Agora o gateway calcula o turno com NTP e envia `current_shift_id` no ACK. O nó de ruído compara com seu turno atual e só reseta quando o valor muda.

### 3. Reboot no meio da jornada apagava a dose
Agora o nó salva checkpoint a cada 5 minutos em NVS. Se reiniciar e continuar no mesmo `shift_id`, restaura dose/LAeq. Se o turno mudou, reinicia.

### 4. Status MQTT online não era retained
Agora tanto o Last Will `online:false` quanto o status normal `online:true` são retained. O status online é publicado imediatamente após a conexão MQTT.

### 5. Sync word
Permanece `0x12` nos três nós.

## Compatibilidade

O layout LoRa mudou, então o firmware V8.1 usa protocolo/schema **9**. Atualize os três ESPs juntos. Firmware V8 e V8.1 não devem ser misturados na mesma bancada.
