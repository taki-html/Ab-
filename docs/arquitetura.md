# PA20-22 — Arquitetura MVP (Fonte Única de Verdade)

> Versão 5. Projeto de aprendizado: o objetivo é entender MQTT, LoRa, Docker e a integração
> firmware ↔ backend ↔ front. Prioridade é funcionar de ponta a ponta, não ser completo.
> Toda decisão aqui foi tomada para **remover** trabalho. O que ficou de fora está no §10.

**O que mudou da v4:** a v5 adota o firmware que está em `firmware/` — hoje a **V8.1**
(firmware `8.1.0`, protocolo/schema `9`). Onde a v4 e o firmware divergiam, ficou o firmware,
exceto nos pontos do §11 e do §13. Na prática:

- Tópicos e JSON passam a ser os do gateway (`fabrica/...`), não mais `pa2022/...`.
- As regras de negócio (dose NR-15, linha de base da vibração) rodam **no nó**, não no backend.
- O comando liga/desliga saiu do MVP: não há caminho de descida até o nó além do ACK (§10).
- O backend é Python (FastAPI + paho-mqtt), igual ao esqueleto em `backend/` e ao subscriber do
  firmware.

**Sobre os outros documentos:**

- `firmware/README.md` e `firmware/docs/*` são do autor do firmware e continuam valendo para
  ligações, bibliotecas, calibração e o histórico de revisões (V8, V8.1). Onde conflitarem com
  este documento, vale este.
- `Estudo_Fourier.pdf` é anterior à v4 e está desatualizado. Vale só como teoria de FFT (§4) e
  procedimento de teste com tom conhecido (§18–22).
- Os diagramas `*.jpeg` são da v4: o fluxo de comando e o WebSocket não existem mais.

---

## 1. Escopo

| Item | Decisão |
|---|---|
| Nó 1 — ruído | ESP32 + INMP441 (I²S) + LCD 16×2 + SX1276. Sketch `Transmissor_Ruido_INMP441_LORA` |
| Nó 2 — vibração | ESP32 DevKit V1 30 pinos + GY-86 (MPU6050 + barômetro BMP180 ou MS5611, autodetectado) + SX1276. Sketch `Transmissor_Vibracao_GY86_LORA` |
| Gateway | ESP32 + SX1276 + Wi-Fi. Sketch `Receptor_Gateway_LORA`. Ponte LoRa → MQTT e relógio da jornada (NTP); sem FFT e sem regra |
| Processamento | **No nó.** FFT, dB(A), dose, velocidade, linha de base. Envia só indicadores |
| LoRa | 915 MHz, ponto a ponto, biblioteca `LoRa` (Sandeep Mistry), ACK + retransmissão. Sem LoRaWAN |
| MQTT no gateway | Biblioteca `MQTT` (Joel Gaehwiler / 256dpi) + ArduinoJson. QoS 1, Last Will |
| Broker | Mosquitto em Docker, no laptop que faz o hotspot |
| Backend | **Um** processo Python: FastAPI + paho-mqtt + PyMySQL |
| Banco | MySQL em Docker, schema `schema_multisensor_v81_mqtt.sql` (`sensor_measurements`) |
| Front | React (vindo do `the-hive`, em `frontend/`) + Recharts. Dashboard em abas: visão geral, vibração, ruído, sensores e rádio, eventos, máquinas e áreas, relatórios (CSV). Polling a cada 2 s (leituras e eventos a cada 5 s). Compilado no build do backend, que serve API e dashboard na porta 8000 |
| App | Android com WebView apontando para o dashboard (`android/`) |
| Sentido dos dados | **Só subida.** Nó → gateway → broker → backend. Desce só o ACK LoRa |

Os três sketches acima são os únicos em `firmware/arduino_ide/`. **Os três têm que estar na
mesma versão** — o protocolo binário muda entre versões e a V8.1 recusa pacotes da V8.

---

## 2. Por que processar no nó

Uma janela bruta de áudio (2048 amostras × 4 bytes) tem 8 KB; um frame LoRa carrega no máximo
255 bytes. Mandando só os indicadores, o pacote de ruído tem 74 bytes, o de vibração 94 e o ACK
47 — cabem em um frame, sem fragmentação.

O preço: o servidor nunca vê o sinal bruto. Mudar a análise exige regravar o firmware, e se um
pico sair errado não dá para saber pelo dashboard se o erro é da aquisição ou da FFT. Os dois nós
imprimem os valores na serial a cada 1 s — é por ali que se depura (§9).

Como a regra também roda no nó, o nó funciona sozinho: o LCD do nó de ruído mostra dB(A) e dose
mesmo sem gateway, e o nó de vibração classifica a condição mesmo sem backend.

---

## 3. Parâmetros de aquisição (os que o firmware usa)

| | Ruído (INMP441) | Vibração (MPU6050) |
|---|---|---|
| `fs` | 32 000 Hz | 1 000 Hz |
| `n` | 2048 | 1024 por eixo |
| Δf = fs/n | 15,625 Hz | 0,977 Hz |
| Faixa analisada | 31 – 15 000 Hz | 5 – 180 Hz (DLPF do MPU em ~184 Hz) |
| Janela | 64 ms, Hann, **contínua** (uma após a outra) | 1,02 s, Hann |
| Intervalo entre pacotes | 5 s + 0–0,7 s aleatório | 5 s + 0–0,7 s aleatório |

- O nó de ruído processa todas as janelas, sem lacuna: dB(A) SLOW, LAeq e dose são integrados
  continuamente. O pacote a cada ~5 s é só um retrato do estado.
- O nó de vibração mede uma janela de 1 s, analisa, e repete; o pacote leva a última análise.
- **O MPU6050 não enxerga acima de ~180 Hz** nesta configuração. O teste de 440/880 Hz é do
  ruído; a vibração é validada com uma fonte abaixo disso (§9).
- O atraso aleatório reduz a chance de os dois nós transmitirem ao mesmo tempo (não há
  coordenação entre eles); o ACK com retransmissão cobre o resto.

---

## 4. Fluxo

```
INMP441 ─I²S─> ESP32 nó 1 ─┐
                           ├─LoRa─> ESP32 gateway ─Wi-Fi/MQTT QoS1─> Mosquitto ─> Python ─> MySQL
GY-86 ───I²C─> ESP32 nó 2 ─┘   <─ACK (+ jornada)─                                  │
                                                                              REST (HTTP)
                                                                                   │
                                                                 React (polling 2 s) ← WebView Android
```

O único tráfego de descida é o ACK LoRa do gateway para o nó, que também leva a jornada atual
(§6). Não existe comando do dashboard para o nó.

---

## 5. Contratos MQTT

**Três tópicos.** Tudo em JSON, **QoS 1**, todos publicados pelo gateway.

| Tópico | Conteúdo | Quando |
|---|---|---|
| `fabrica/area/01/ruido` | Leitura do nó de ruído (`01` = `area_id`) | A cada pacote recebido (~5 s) |
| `fabrica/maquina/01/vibracao` | Leitura do nó de vibração (`01` = `machine_id`) | A cada pacote recebido (~5 s) |
| `fabrica/gateway/01/status` | Estado do gateway, **retained** | Ao conectar e a cada 30 s; Last Will ao cair |

O backend assina `fabrica/#` com QoS 1. O formato exato é o que `noiseJson()`, `vibJson()` e
`publishGatewayStatus()` montam em `Receptor_Gateway_LORA.ino` — se mudar lá, muda aqui. Campo
indisponível vem como `null`; booleanos são `true`/`false` de verdade.

**Campos comuns às duas leituras**

| Campo | Quem preenche | Para quê |
|---|---|---|
| `schema_version` | gateway | Sempre `9` nesta versão. Outro valor = firmware de versão diferente |
| `sensor_type` | gateway | `"NOISE"` ou `"VIBRATION"` |
| `device_id` | gateway | `"RUIDO_FABRICA_<area>"`, `"VIBRACAO_MAQUINA_<maquina>"` |
| `node_id` | nó | `1` = ruído, `2` = vibração (`100` é o gateway) |
| `boot_id` | nó | 16 caracteres hex, sorteado a cada vez que o nó liga |
| `seq` | nó | Contador que só cresce, guardado na flash. Buraco = pacote perdido |
| `timestamp_unix`, `timestamp_utc`, `timestamp_valid` | gateway (NTP) | Hora da recepção LoRa. `timestamp_valid: false` enquanto o NTP não sincronizou |
| `radio_rssi_dbm`, `radio_snr_db` | gateway | Qualidade do link, medida na recepção |
| `fft_sample_rate_hz`, `fft_size`, `fft_resolution_hz` | gateway (fixo) | Parâmetros do §3 |
| `gateway_id`, `transport`, `packet_crc_valid` | gateway | `"GATEWAY_01"`, `"LORA_SX1276"`, sempre `true` |

Uma leitura é identificada por **`device_id` + `boot_id` + `seq`** — é a chave única no banco.

**Hora da leitura:** vale `timestamp_utc` do gateway, porque o gateway segura até 32 pacotes na
fila se o broker cair e publica depois. Se `timestamp_valid` for `false`, o backend usa a hora de
chegada.

**Leitura — ruído** (nó calibrado)
```json
{
  "schema_version": 9, "sensor_type": "NOISE", "device_id": "RUIDO_FABRICA_01",
  "gateway_id": "GATEWAY_01", "node_id": 1, "boot_id": "3FA2C91B07D4E655", "seq": 1234,
  "timestamp_unix": 1793188800, "timestamp_valid": true, "timestamp_utc": "2026-10-28T12:00:00Z",
  "transport": "LORA_SX1276", "radio_rssi_dbm": -71, "radio_snr_db": 9.5, "packet_crc_valid": true,
  "area_id": 1, "shift_id": 202610281,
  "spl_dba_slow": 78.4, "laeq_dba": 76.9, "max_dba": 91.2, "dominant_frequency_hz": 437.5,
  "calibration_valid": true, "safety_valid": true, "calibration_source": "USER",
  "exposure_status": "OK", "protector_status": "SEM_INDICACAO_85",
  "nr15_dose_pct": 12.35, "max_exposure_minutes": null, "remaining_minutes": null,
  "required_attenuation_db": 0.0, "protector_nrrsf_db": 0.0, "estimated_protected_dba": 78.4,
  "fft_sample_rate_hz": 32000, "fft_size": 2048, "fft_resolution_hz": 15.625,
  "noise_band_31_125_pct": 4.10, "noise_band_125_250_pct": 6.20, "noise_band_250_500_pct": 11.50,
  "noise_band_500_1000_pct": 30.40, "noise_band_1000_2000_pct": 25.00,
  "noise_band_2000_4000_pct": 14.30, "noise_band_4000_8000_pct": 6.90,
  "noise_band_8000_15000_pct": 1.60
}
```
- `spl_dba_slow`: nível com ponderação A e constante SLOW (1 s), em dB(A).
- `laeq_dba`, `max_dba`, `nr15_dose_pct`: acumulados **na jornada `shift_id`** (§6).
- `shift_id`: `AAAAMMDDT`, T = 1 (06–14 h), 2 (14–22 h), 3 (22–06 h), hora de Brasília.
  `null` enquanto o nó ainda não recebeu a jornada do gateway.
- `max_exposure_minutes`, `remaining_minutes`: `null` abaixo de 85 dB(A).
- `dominant_frequency_hz`: bin de maior potência (sem ponderação A), resolução 15,6 Hz.
- `noise_band_*_pct`: % da potência ponderada A em cada faixa. Soma ≈ 100.
- `exposure_status`: `OK`, `ATENCAO`, `DOSE_EXCEDIDA`, `CRITICO_115`, `NAO_CALIBRADO`.
- `protector_status`: `SEM_INDICACAO_85`, `SELECIONAR_EPI`, `EPI_OK`, `EPI_INSUFICIENTE`,
  `CRITICO`, `NAO_CALIBRADO`.

**Nó não calibrado** (`calibration_valid: false`): `calibration_source` é `"DATASHEET_APPROX"`,
`safety_valid` é `false`, os dois status vêm `NAO_CALIBRADO` e `nr15_dose_pct`,
`max_exposure_minutes`, `remaining_minutes`, `required_attenuation_db` e
`estimated_protected_dba` vêm `null`. dB(A) e LAeq continuam chegando, como estimativa.

**Leitura — vibração**
```json
{
  "schema_version": 9, "sensor_type": "VIBRATION", "device_id": "VIBRACAO_MAQUINA_01",
  "gateway_id": "GATEWAY_01", "node_id": 2, "boot_id": "91C04E2BA7F3D018", "seq": 88,
  "timestamp_unix": 1793188805, "timestamp_valid": true, "timestamp_utc": "2026-10-28T12:00:05Z",
  "transport": "LORA_SX1276", "radio_rssi_dbm": -80, "radio_snr_db": 6.0, "packet_crc_valid": true,
  "machine_id": 1,
  "rms_x_g": 0.0120, "rms_y_g": 0.0100, "rms_z_g": 0.0310,
  "rms_vector_g": 0.0347, "rms_vector_m_s2": 0.3403, "peak_g": 0.1050,
  "velocity_rms_mm_s_est": 1.80, "displacement_rms_um_est": 9.40,
  "dominant_frequency_hz": 29.30, "peak_2_frequency_hz": 58.59, "peak_3_frequency_hz": 0.00,
  "dominant_rpm_est": 1758, "crest_factor": 3.03, "dominant_axis": "Z",
  "condition_status": "NORMAL",
  "environment_valid": true, "ambient_temperature_c": 24.85, "pressure_hpa": 1012.40,
  "fft_sample_rate_hz": 1000, "fft_size": 1024, "fft_resolution_hz": 0.9765625,
  "vib_band_5_10_pct": 2.10, "vib_band_10_25_pct": 8.40, "vib_band_25_50_pct": 61.30,
  "vib_band_50_100_pct": 22.00, "vib_band_100_150_pct": 4.50, "vib_band_150_180_pct": 1.70
}
```
- Aceleração em g, **sem a gravidade** (média da janela removida).
- `velocity_rms_mm_s_est`, `displacement_rms_um_est`: integrados no domínio da frequência,
  só acima de 10 Hz. São estimativas (MEMS barato, banda até 180 Hz, não 1 kHz como a ISO 20816).
- `peak_2/3_frequency_hz`: `0.00` quando não há segundo/terceiro pico com ≥ 5% da potência do
  principal.
- `dominant_rpm_est` = `dominant_frequency_hz × 60`. Só é RPM se o pico dominante for o 1× da
  rotação — o firmware não tem como saber.
- `condition_status`: `SEM_BASELINE`, `NORMAL`, `ATENCAO`, `ANOMALIA` (regra no §8).
- `ambient_temperature_c`, `pressure_hpa`: do barômetro; `null` com `environment_valid: false`
  se ele não responder.
- `vib_band_*_pct`: % da potência de aceleração (soma dos 3 eixos) em cada faixa.

**Status do gateway** (retained)
```json
{ "gateway_id": "GATEWAY_01", "online": true, "ip": "192.168.137.119",
  "timestamp_unix": 1793188800, "timestamp_valid": true,
  "noise_packets": 512, "vibration_packets": 498, "crc_errors": 3, "queue_drops": 0,
  "firmware": "8.1.0", "shift_id": 202610281 }
```
Se o gateway cair, o broker publica o Last Will no mesmo tópico, também retained:
`{"gateway_id":"GATEWAY_01","online":false}`. O backend considera o gateway online se o último
status tem `online: true` **e** chegou há menos de 75 s.

---

## 6. Firmware

**Rádio — tem que ser igual nos três ESP32** (está em cada `Config.h`)

| Parâmetro | Valor |
|---|---|
| Frequência | 915 MHz |
| Spreading factor | SF7 |
| Banda | 125 kHz |
| Coding rate | 4/5 |
| Sync word | `0x12` (rede privada) |
| Potência | 14 dBm |
| CRC do rádio | ligado |

**Protocolo binário:** `LoraProtocol.h` define cabeçalho (`magic` "NGL9", versão 9, tipo, origem,
destino, tamanho do payload, `boot_id`, `seq`), payload e CRC32. **O arquivo é copiado nos três
sketches e tem que ser idêntico nos três** — mudou em um, copie para os outros e regrave as três
placas.

**Nó**

1. A cada ~5 s monta um pacote com o estado atual e põe na fila de rádio.
2. Envia e espera ACK por 900 ms. O ACK só vale se vier do gateway e citar o mesmo `boot_id`,
   `seq` e tipo. Sem ACK, tenta de novo (até 3 vezes, com espera aleatória).
3. `seq` é reservado em blocos de 256 na flash: não se repete depois de reiniciar, mas pode pular.
   `boot_id` muda a cada boot, então mesmo uma flash apagada não gera chave repetida.
4. **Jornada (só o nó de ruído):** o nó não tem relógio. Cada ACK traz a jornada atual calculada
   pelo gateway. Se for diferente da do nó, o nó zera dose, LAeq e máximo e adota a nova. O estado
   da jornada é salvo na flash a cada 5 min; um reboot na mesma jornada continua de onde parou.
5. Comandos pela serial (115200 baud, USB):
   - ruído: `CAL P1 <dB>`, `CAL P2 <dB>` (média dos últimos ~2 s), `CAL SAVE`, `CAL SHOW`,
     `CAL RESET`, `SHIFT SHOW`, `SHIFT RESET`, `EPI SHOW`
   - vibração: `BASE START`, `BASE SAVE`, `BASE SHOW`, `BASE RESET`, `I2C SCAN`, `ENV SHOW`

**Gateway**

1. Pacote LoRa → confere magic, versão, destino, origem, tamanho do payload e CRC32.
2. Mesmo `origem + boot_id` com `seq` não maior que o último = retransmissão: responde ACK de
   novo e descarta.
3. Pacote de ruído com jornada diferente da atual: **não publica** (a dose seria da jornada
   anterior), responde ACK com a jornada nova. O pacote seguinte já vem certo.
4. Senão enfileira (32 posições, em RAM) e responde ACK. ACK quer dizer "aceito na fila", não
   "gravado no banco".
5. Outra tarefa tira da fila, monta o JSON e publica com QoS 1. Se o publish falhar, o pacote
   fica na fila.
6. Reconecta Wi-Fi e MQTT sozinho e volta a pedir NTP (`pool.ntp.org`) quando o Wi-Fi volta. O
   hotspot precisa ter internet.
7. IP fixo `192.168.137.119`, `GET /health` devolve contadores em JSON.
8. O broker é o laptop do hotspot, `192.168.137.1:1883` (`secrets.h`) — não `localhost`.

---

## 7. Backend — um processo

Python, no mesmo processo: o cliente paho-mqtt (thread própria), o FastAPI (REST), o acesso ao
MySQL e os arquivos do dashboard compilado. Não são serviços separados: tudo sai pela porta 8000.

A ingestão segue o `firmware/backend/mqtt/mqtt_to_mysql.py`:

- sessão MQTT persistente (`clean_session=False`), assinatura QoS 1 e **ACK manual**: a mensagem
  só é confirmada ao broker depois do `COMMIT`. Se o backend cair no meio, o broker reentrega;
- valida `schema_version == 9`, campos obrigatórios, tipos e se o tópico bate com o payload;
  payload inválido é confirmado e descartado (senão o broker reentregaria para sempre);
- `INSERT` simples; chave duplicada (erro 1062) é a mesma leitura reentregue e é ignorada.

O status do gateway **não** passa por essa validação: é tratado à parte e guardado em memória
(último status + hora de chegada).

**Banco — uma tabela.** O schema é `firmware/backend/sql/schema_multisensor_v81_mqtt.sql`
(banco `audio_industrial`, tabela `sensor_measurements`, `UNIQUE(device_id, boot_id, seq)`),
usado sem alteração como script de inicialização do MySQL no compose. Não há tabela de eventos:
uma mudança de status é calculada na consulta com `LAG()` sobre a coluna de status.

**Endpoints**

| Rota | Faz |
|---|---|
| `GET /api/nodes` | Um item por `device_id`: tipo, última leitura, `online`, status exibido (§8), `calibration_valid`, jornada atual e perda de pacotes |
| `GET /api/readings?device=RUIDO_FABRICA_01&limit=50` | Últimas leituras com o JSON completo |
| `GET /api/events?device=RUIDO_FABRICA_01&limit=50` | Mudanças de status (`exposure_status` no ruído, `condition_status` na vibração) |
| `GET /api/gateway` | Último status do gateway, hora de chegada e `online` |

- `online` (nó) = recebeu leitura nos últimos 20 s (≈ 3 intervalos).
- Perda de pacotes = buracos em `seq` **dentro do mesmo `boot_id`**, nas últimas 24 h. Eventos
  olham os últimos 7 dias. As duas janelas existem para a consulta de 2 em 2 s não varrer a tabela. Ao trocar de `boot_id` o
  `seq` pode pular até 256 — é reserva de bloco, não perda. Um pacote por troca de jornada também
  some de propósito (§6, gateway 3).

---

## 8. Regras de negócio

As regras rodam **no nó**. O backend só guarda, mostra e marca mudança de status.

**Ruído (no nó, `NoiseSafety.cpp`)**

- Sem calibração do usuário (`CAL SAVE`), nada de NR-15: status `NAO_CALIBRADO`, dose não soma,
  LCD mostra "CALIBRAR dB(A)".
- Calibrado: tempo máximo de exposição pela tabela do Anexo 1 da NR-15 (85 dB(A) → 480 min, … ,
  115 dB(A) → 7 min). Nível entre degraus usa o degrau acima (o mais restritivo).
- Dose = soma de (tempo em cada nível / tempo permitido naquele nível). Abaixo de 85 dB(A) não soma.
- `exposure_status`: `CRITICO_115` se > 115 dB(A); `DOSE_EXCEDIDA` se dose ≥ 100%;
  `ATENCAO` se ≥ 85 dB(A) ou dose ≥ 50%; senão `OK`.
- `protector_status`: compara o nível com o NRRsf cadastrado em `Config.h`
  (`PROTECTOR_NRR_SF_DB`, hoje 0 = nenhum protetor cadastrado).

**No backend, uma trava:** o status de ruído exibido vem de `exposure_status` só quando
`safety_valid` é `true`; senão é `NAO_CALIBRADO` e o dB(A) aparece marcado como "estimativa de
datasheet". O firmware V8.1 já faz isso; a trava garante que um firmware mal configurado não
mostre `OK` no dashboard.

**Vibração (no nó, `VibrationProfile.cpp`)**

- Linha de base: com a máquina saudável em regime normal, `BASE START` pela serial, espere pelo
  menos 20 janelas (~20 s; mais é melhor), `BASE SAVE`. Fica na flash do nó.
- Para cada janela, calcula z = |valor − média| / desvio para velocidade, deslocamento e
  frequência dominante (desvio com piso: 0,2 mm/s, 2 µm, 2 Hz), e a distância espectral entre
  as bandas atuais e as da base.
- `ANOMALIA` se algum z ≥ 3 ou distância ≥ 15%; `ATENCAO` se algum z ≥ 2 ou distância ≥ 8%;
  senão `NORMAL`. Sem base salva: `SEM_BASELINE`.
- Uma base gravada pela V7 não é reaproveitada (a escala mudou na V8): grave de novo.

**Picos no firmware — cuidado:** o nó de vibração já faz o certo (exclui ±8 Hz em volta de cada
pico escolhido, para a janela de Hann não fazer o mesmo pico contar três vezes). O nó de ruído
envia só o pico dominante, sem interpolação — por isso o erro aceitável é Δf = 15,6 Hz.

---

## 9. Ordem de construção

Cada etapa é testável sozinha. **O hardware só entra na etapa 7** — até lá um nó falso
(`fake-node.py`) publica JSON no formato do §5 nos três tópicos, fazendo o papel dos dois nós e
do gateway. Ele não roda FFT: a FFT é validada no hardware, com tom conhecido.

| # | Etapa | Como sabe que funcionou |
|---|---|---|
| 0 | Documentação v5 | Este arquivo |
| 1 | Mosquitto no compose | `mosquitto_pub` e `mosquitto_sub` conversam |
| 2 | Backend Python assina `fabrica/#` + `fake-node.py` | Log mostra leituras dos dois tipos e o status do gateway |
| 3 | MySQL no compose com o schema V8.1 | `SELECT` mostra leituras; a mesma leitura publicada duas vezes vira uma linha |
| 4 | API REST | `curl` nos endpoints; ruído com `safety_valid: false` aparece `NAO_CALIBRADO` |
| 5 | Dashboard (`the-hive`) | Leituras falsas aparecem no navegador; mudança de status vira evento |
| 6 | App Android (WebView) | Dashboard abre no celular |
| 7 | Firmware real no lugar do nó falso | Mesmos testes, com rádio (ordem de teste no `firmware/README.md`). Depende do §13 |

**Validação com sinal conhecido** (procedimento do `Estudo_Fourier.pdf`, §18–22), olhando a
serial do nó:

- Ruído: tom de 440 Hz e depois 880 Hz no celular, perto do INMP441. Esperado 437,5 e 875,0 Hz
  (bin mais próximo). Aceite: erro ≤ Δf (15,6 Hz) e o pico **muda** quando o tom muda.
  10 coletas por frequência, média e desvio padrão na tabela do relatório.
- Vibração: alto-falante tocando 100 Hz com o GY-86 encostado no cone. Aceite: erro ≤ 1 Hz.
- Nível: dois pontos contra um sonômetro de referência (`CAL P1`, `CAL P2`, `CAL SAVE` — ver
  `firmware/docs/RUIDO_NR15_CALIBRACAO.md`), e depois `SHIFT RESET` para a jornada não misturar
  energia de antes da calibração. Sem isso, nenhum dB(A) vai para o relatório como medida.

---

## 10. Fora do MVP (registrado, não implementado)

- **Comando liga/desliga a amostragem** e qualquer outra descida até o nó além do ACK. O nó só
  escuta o rádio durante os 900 ms de espera do ACK; para receber comando precisaria ficar em RX
  contínuo e o gateway precisaria assinar um tópico de comando. Era a etapa 6 da v4.
- Linha de base, calibração e `SHIFT RESET` pelo dashboard (hoje só pela serial, no local).
- Turnos configuráveis: hoje são três fixos (06/14/22 h, UTC−3) no `Config.h` do gateway.
- Fila do gateway persistente: hoje é RAM (§12).
- WebSocket (é polling), HTTPS, TLS e autenticação no broker.
- Análise de envelope (exige banda de kHz; o MPU6050 vai até ~180 Hz aqui).
- Snapshot de sinal bruto sob demanda (exigiria fragmentação).
- Magnetômetro do GY-86.
- Alertas por e-mail/push, modelos de anomalia/ML.
- Múltiplos gateways, OTA de firmware, política de retenção do histórico.

---

## 11. Decisões de segurança que permanecem

1. **O sistema não comanda a máquina industrial.** Na v5 não há nem comando para o nó.
2. **Os indicadores de ruído são indicativos, não avaliação NR-15.** Um INMP441 num ponto fixo
   não é dosímetro nem medidor tipo 1/2, e não mede na zona auditiva do trabalhador. O dashboard
   e o relatório nunca apresentam `EPI_OK`, dose ou tempo restante como conformidade — sempre
   como estimativa. Sem calibração (`safety_valid: false`), não apresentam status nenhum (§8).
3. **O NRRsf de `Config.h` tem que ser o de um protetor real com CA válido**, ou ficar 0.

---

## 12. Limitações conhecidas (declare no relatório)

- dB(A) só tem valor de medida depois da calibração em dois pontos contra sonômetro; antes disso
  é estimativa pela sensibilidade típica do datasheet.
- A jornada vem do NTP do gateway. Sem internet no hotspot, o gateway não sabe a hora, a jornada
  não vira e a dose continua somando.
- O microfone ouve o ambiente inteiro, inclusive as outras máquinas da oficina.
- MPU6050 é MEMS barato: banda útil até ~180 Hz e ruído alto; velocidade e deslocamento são
  estimativas, não substituem acelerômetro industrial nem a ISO 20816.
- RPM estimado = pico dominante × 60, válido só se o pico for o 1× da rotação.
- Retransmissão cobre perda ocasional; pacote sem ACK após 3 tentativas é perdido (o `seq` mostra).
- A fila do gateway é RAM: se ele perder energia depois do ACK e antes do publish, a leitura some.
- Hora depende de NTP no gateway; sem ela, vale a hora de chegada no backend.
- Broker e API sem autenticação — aceitável em rede local de laboratório, não em produção.

---

## 13. Pendências no firmware (combinar com o autor)

A V8.1 resolveu as seis pendências da revisão da V7 (estado de segurança sem calibração e LCD,
duplicata no banco, jornada automática, sync word, Last Will, código legado). Ficaram estas,
encontradas na revisão da V8.1. Nenhuma impede as etapas 1–6, que usam o nó falso; **as duas
primeiras impedem a etapa 7**.

| # | Onde | Problema | Correção sugerida |
|---|---|---|---|
| 1 | `Receptor_Gateway_LORA.ino` | `MQTTClient mqtt(256,256)`: o buffer de escrita é de 256 bytes, mas o JSON de ruído tem ~1060 bytes e o de vibração ~1010. O publish falha sempre, o pacote fica preso no início da fila e **nenhuma leitura chega ao broker**. O status (~235 bytes + tópico) fica no limite | `MQTTClient mqtt(256, 2048);`. Na bancada, o sintoma é `[MQTT] falha publish err=-1` em loop |
| 2 | `VibrationProfile.cpp`, linha 5 | `namespace{... // "VIB8"}`: o `}` que fecha o namespace ficou dentro do comentário. **O sketch de vibração não compila** | Tirar o `}` do comentário: `namespace{constexpr uint32_t MAGIC=0x56494238u;} // "VIB8"` |
| 3 | Três sketches | A V8.1 nunca foi compilada (dito no `CHECKLIST_REVISAO_V8.md`) | Compilar os três no Arduino IDE (ESP32 core 3.x, bibliotecas do `BIBLIOTECAS_ARDUINO.md`) antes de ir para a bancada |
| 4 | `mqtt_to_mysql.py` | Assina `fabrica/#` e trata o status do gateway como leitura inválida: um `[ERRO]` no log a cada 30 s | Só afeta o script do autor; o backend da etapa 2 trata o status à parte (§7) |
