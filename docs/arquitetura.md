# PA20-22 — Arquitetura MVP (Fonte Única de Verdade)

> Versão 4. Projeto de aprendizado: o objetivo é entender MQTT, LoRa, Docker e a integração
> firmware ↔ backend ↔ front. Prioridade é funcionar de ponta a ponta, não ser completo.
> Toda decisão aqui foi tomada para **remover** trabalho. O que ficou de fora está no §10.

**Sobre os outros documentos em `docs/`:**

- `Estudo_Fourier.pdf` é **anterior a esta versão e está desatualizado** (KY-037, API PHP, HTTP
  direto do ESP32, Chart.js puro). Continua valendo como referência teórica de FFT (§4) e do
  procedimento de teste com 440/880 Hz (§18–22). Onde conflitar, vale este documento.
- Os diagramas `*.jpeg` estão quase alinhados com esta versão. Divergências: WebSocket e HTTPS
  estão fora do MVP (é polling sobre HTTP), análise de envelope está fora, e o Leq é calculado no
  backend, não no nó.

---

## 1. Escopo

| Item | Decisão |
|---|---|
| Nó 1 — áudio | ESP32 + INMP441 (I²S) + SX1276 |
| Nó 2 — vibração | ESP32 + GY-87 + SX1276. **Só o acelerômetro do MPU6050** é usado; magnetômetro e barômetro ficam de fora |
| Processamento | **No nó.** O ESP32 faz a FFT e envia só indicadores (features), nunca amostras brutas |
| Gateway | ESP32 + SX1276 + Wi-Fi. Ponte LoRa ↔ MQTT, sem lógica de negócio |
| LoRa | 915 MHz, ponto a ponto, biblioteca `LoRa` (Sandeep Mistry). **Sem LoRaWAN, sem TTN** |
| Energia | Todos os ESP32 na tomada → os nós ficam **sempre escutando** o rádio |
| Broker | Mosquitto em Docker |
| Backend | **Um** processo Node.js: Express + mqtt.js + mysql2 |
| Banco | MySQL em Docker |
| Front | React (`the-hive`) + Chart.js, polling a cada 2 s |
| App | Android com WebView apontando para o dashboard |
| Comando | Liga/desliga a amostragem de um nó |
| Regra | Linha de base + alerta NORMAL / MANUTENCAO / CRITICO |

---

## 2. Por que processar no nó

Uma janela bruta de áudio (4096 amostras) tem 8 KB; um frame LoRa carrega no máximo 255 bytes.
Mandar bruto obrigaria a fragmentar e remontar, ou a usar janelas minúsculas com resolução ruim.
Mandando só os indicadores, **um pacote tem menos de 100 bytes, cabe em um frame e não existe
fragmentação.** É também o que sensores industriais sem fio fazem na prática.

O preço: o servidor nunca vê o sinal bruto. Mudar a análise exige regravar o firmware, e se um
pico sair errado não dá para saber pelo dashboard se o erro é da aquisição ou da FFT. Por isso o
firmware deve ter um modo debug que imprime as amostras brutas na serial (§8).

---

## 3. Parâmetros de aquisição (sugestão — o firmware decide)

O pacote informa `fs` e `n`, então o backend funciona com qualquer valor. Estes são os sugeridos:

| | Áudio (INMP441) | Vibração (MPU6050) |
|---|---|---|
| `fs` | 16 000 Hz | 1 000 Hz (máximo do acelerômetro) |
| `n` | 4096 | 1024 por eixo |
| Δf = fs/n | ≈ 3,9 Hz | ≈ 1 Hz |
| Banda útil (Nyquist) | 0 – 8 000 Hz | 0 – 500 Hz |
| Janela | 256 ms, Hann | 1,02 s, Hann |
| Intervalo entre pacotes | 10 s + 0–1 s aleatório | 10 s + 0–1 s aleatório |

- O INMP441 não funciona abaixo de ~8 kHz (limite do clock I²S), por isso 16 kHz.
- **O MPU6050 não enxerga acima de 500 Hz.** O teste de 440/880 Hz é do áudio; a vibração é
  validada com uma fonte abaixo de 500 Hz (§9).
- O atraso aleatório reduz a chance de os dois nós transmitirem ao mesmo tempo (não há
  coordenação entre eles).

---

## 4. Fluxo

```
INMP441 ─I²S─> ESP32 nó 1 ─┐
                           ├─LoRa─> ESP32 gateway ─MQTT─> Mosquitto ─> Node.js ─> MySQL
GY-87 ───I²C─> ESP32 nó 2 ─┘                                              │
                                                                     REST (HTTP)
                                                                          │
                                                        React (polling 2 s) ← WebView Android
```

O comando faz o caminho inverso: React → POST → Node.js publica MQTT → gateway → LoRa → nó.
O nó confirma na hora com um pacote de status, que sobe pelo mesmo caminho da telemetria.

---

## 5. Contratos MQTT

**Três tópicos.** Tudo em JSON. QoS 0 (é o que a `PubSubClient` do ESP32 publica).

| Tópico | Sentido | Quando |
|---|---|---|
| `pa2022/telemetry` | Gateway → Backend | A cada leitura (nó amostrando) |
| `pa2022/status` | Gateway → Backend | Confirmação de comando e heartbeat do nó pausado |
| `pa2022/cmd` | Backend → Gateway | Usuário clicou liga/desliga |

Campos comuns a todo pacote que sobe:

| Campo | Quem preenche | Para quê |
|---|---|---|
| `nodeId` | nó | `"n1"`, `"n2"` |
| `seq` | nó | Contador que só cresce (0–65535). Buraco na sequência = pacote perdido |
| `rssi`, `snr` | **gateway** | Qualidade do link de rádio, medida na recepção |

Sem timestamp: quem carimba é o backend, na chegada (UTC).

**Telemetria — áudio**
```json
{
  "nodeId": "n1", "sensor": "audio", "seq": 1234, "fs": 16000, "n": 4096,
  "rms_dbfs": -32.1, "peak_dbfs": -18.4, "crest": 3.2,
  "bands_dbfs": [-61.0, -55.2, -48.9, -40.3, -35.0, -38.7, -45.1, -58.3],
  "peaks": [ { "hz": 440.2, "amp": -20.1 }, { "hz": 880.5, "amp": -31.7 } ],
  "rssi": -71, "snr": 9.5
}
```
- `rms_dbfs`, `peak_dbfs`: nível RMS e pico da janela, em dBFS (0 = fundo de escala).
- `crest`: fator de crista = pico / RMS (linear).
- `bands_dbfs`: energia em 8 bandas de oitava, centros 63, 125, 250, 500, 1k, 2k, 4k e 8k Hz.
- `peaks`: até 5 picos, do maior para o menor, `amp` em dBFS.

**Telemetria — vibração**
```json
{
  "nodeId": "n2", "sensor": "vib", "seq": 88, "fs": 1000, "n": 1024,
  "x": { "rms": 0.012, "peak": 0.041, "crest": 3.4, "peaks": [ { "hz": 29.3, "amp": 0.008 } ] },
  "y": { "rms": 0.010, "peak": 0.030, "crest": 3.0, "peaks": [] },
  "z": { "rms": 0.031, "peak": 0.095, "crest": 3.1, "peaks": [ { "hz": 29.3, "amp": 0.021 } ] },
  "vel_rms_mm_s": 1.8,
  "rssi": -80, "snr": 6.0
}
```
- Valores de aceleração em g, **sem a gravidade** (média da janela removida antes da FFT).
- `peaks` por eixo: até 5, do maior para o menor.
- `vel_rms_mm_s` é **opcional** (velocidade RMS, métrica da ISO 20816). Mande se implementar.

Campos extras que o firmware quiser mandar são guardados sem quebrar nada (o backend salva o
JSON inteiro).

**Status (confirmação e heartbeat)**
```json
{ "nodeId": "n1", "sampling": false, "seq": 1240, "rssi": -72, "snr": 9.0 }
```

**Comando**
```json
{ "nodeId": "n1", "sampling": false }
```
O comando diz o **valor desejado**, não "inverta". Repetir o mesmo comando é inofensivo — se a
confirmação não chegar, o usuário clica de novo.

---

## 6. Comportamento do firmware

O formato binário do pacote LoRa é livre (decisão do firmware), com duas regras: **um pacote
≤ 255 bytes**, e o gateway traduz para exatamente o JSON do §5.

**Rádio — tem que ser igual nos três ESP32**

| Parâmetro | Valor sugerido |
|---|---|
| Frequência | 915 MHz |
| Spreading factor | SF7 (≈ 0,2 s no ar para 100 bytes). Suba para SF9 só se faltar alcance |
| Banda | 125 kHz |
| Coding rate | 4/5 |
| Sync word | `0x12` |

**Nó**

1. Fica em RX contínuo; só sai para amostrar/transmitir.
2. `sampling = true`: a cada 10 s (+ atraso aleatório) adquire, calcula e envia telemetria.
3. `sampling = false`: a cada 10 s envia um status (heartbeat). Sem isso o dashboard não distingue
   "pausado" de "desligado".
4. Recebeu comando com o seu `nodeId`: aplica e **envia um status na hora** (é a confirmação).
5. Ignora pacotes que não são comandos para ele (o rádio é broadcast: os nós ouvem um ao outro).
6. Liga sempre com `sampling = true`.

**Gateway**

1. Pacote LoRa recebido → decodifica → acrescenta `rssi`/`snr` → publica no tópico certo.
2. Mensagem em `pa2022/cmd` → transmite por LoRa na hora → volta para RX.
3. Reconecta Wi-Fi e MQTT sozinho se cair.
4. O broker **não é `localhost`**: é o IP do laptop na rede local (ver README).

---

## 7. Backend — um processo

Node.js com três peças no mesmo processo: o cliente MQTT (eventos, não bloqueia), o Express
(REST) e o pool do MySQL. Não são serviços separados, não precisa de fila.

Ao receber **telemetria**: atualiza o nó, calcula `level` e `status` (§8), grava a leitura, e
grava um evento se o status mudou. Ao receber **status**: atualiza o nó e confirma o comando
pendente.

**Endpoints**

| Rota | Faz |
|---|---|
| `GET /api/nodes` | Nós com `sampling`, `last_seen`, `online`, `status`, linha de base, comando pendente, Leq da última hora (áudio) e perda de pacotes |
| `GET /api/readings?node=n1&limit=50` | Últimas leituras com o JSON completo |
| `GET /api/events?node=n1&limit=50` | Mudanças de status |
| `POST /api/nodes/:id/sampling` | Corpo `{"sampling": false}`. Grava o comando e publica no MQTT |
| `POST /api/nodes/:id/baseline` | Corpo `{"minutes": 10}`. Grava a linha de base a partir das leituras do período |

`online` = recebeu qualquer pacote nos últimos 30 s.

**Banco — cinco tabelas**

```sql
node     (id PK, sensor, sampling, last_seen)
reading  (id, node_id, ts, level, peak_hz, status, features JSON)
baseline (node_id PK, level_mean, level_std, samples, created_at)
command  (id, node_id, ts, sampling, confirmed_at)
event    (id, node_id, ts, status, level)
```

O JSON inteiro do pacote vai em `reading.features`. `level` e `peak_hz` são cópias para o
gráfico e a regra não precisarem abrir o JSON.

---

## 8. Regra de negócio — linha de base

**Um número por leitura**, o `level`:

| Sensor | `level` | `peak_hz` |
|---|---|---|
| Áudio | `rms_dbfs` | `peaks[0].hz` |
| Vibração | maior `rms` entre x, y, z | `peaks[0].hz` desse eixo |

**Linha de base:** com a máquina em condição normal, o operador clica "registrar linha de base".
O backend pega as leituras dos últimos N minutos (mínimo 10 leituras) e guarda média (μ) e
desvio padrão (σ) do `level`. Para σ não ser zero num sinal muito estável:
`σ = max(σ, 5% de |μ|)`.

**Status de cada leitura:**

| Condição | Status |
|---|---|
| sem linha de base | `SEM_BASE` |
| `level ≤ μ + 2σ` | `NORMAL` |
| `μ + 2σ < level ≤ μ + 3σ` | `MANUTENCAO` |
| `level > μ + 3σ` | `CRITICO` |

**Leq (áudio):** média energética dos `rms_dbfs` da última hora,
`Leq = 10·log10(média(10^(rms/10)))`. É uma estimativa: o nó mede 256 ms a cada ~10 s, não o
tempo todo.

**Picos no firmware — cuidado:** não pegue os 5 bins mais altos. A janela de Hann espalha cada
pico pelos bins vizinhos, então o "top 5" vira 440, 436, 444, 432, 448 Hz — o mesmo tom. Pegue
**máximos locais** (bin maior que os dois vizinhos). Interpolação parabólica no pico
(`majorPeakParabola` no arduinoFFT) melhora a precisão abaixo de Δf.

---

## 9. Ordem de construção

Cada etapa é testável sozinha. **O hardware só entra na etapa 9** — até lá um nó falso
(`fake-node.js`) faz o papel dos dois nós e do gateway. Ele gera um tom de verdade e roda a mesma
FFT e a mesma escolha de picos do firmware, então serve também de **referência**: mesmo tom no
ESP32 e no nó falso, se os picos diferirem, o erro está no firmware.

| # | Etapa | Como sabe que funcionou |
|---|---|---|
| 0 | Documentação v4 | Este arquivo |
| 1 | Mosquitto no compose | `mosquitto_pub` e `mosquitto_sub` conversam |
| 2 | Node.js assina os tópicos + `fake-node.js` | Log mostra pico em 440 Hz e depois 880 Hz |
| 3 | MySQL + gravação | `SELECT` mostra leituras, nós e eventos |
| 4 | API REST | `curl` nos endpoints |
| 5 | Dashboard (`the-hive`) | Tom falso aparece no navegador |
| 6 | Comando liga/desliga | Botão para e retoma o fluxo; status pendente → confirmado |
| 7 | Linha de base e alertas | Base com o nó falso normal; aumenta o nível → CRITICO |
| 8 | App Android (WebView) | Dashboard abre no celular |
| 9 | Firmware real no lugar do nó falso | Mesmos testes, com rádio |

**Validação com sinal conhecido** (procedimento do `Estudo_Fourier.pdf`, §18–22):

- Áudio: tom de 440 Hz e depois 880 Hz no celular, perto do INMP441. Aceite: pico dominante com
  erro ≤ Δf (≈ 3,9 Hz), e o pico **muda** quando o tom muda. 10 coletas por frequência, média e
  desvio padrão na tabela do relatório.
- Vibração: alto-falante tocando 100 Hz com o GY-87 encostado no cone. Mesmo critério (Δf ≈ 1 Hz).

Se a FFT não acha o pico de um tom conhecido, o problema é o código, não o rádio. O modo debug do
firmware (amostras brutas na serial) existe para isso.

---

## 10. Fora do MVP (registrado, não implementado)

- WebSocket (é polling) e HTTPS/autenticação
- Análise de envelope (exige banda de kHz; o MPU6050 vai até 500 Hz)
- Snapshot de sinal bruto sob demanda (exigiria fragmentação)
- Calibração do microfone em dB SPL (hoje é dBFS, relativo)
- Magnetômetro e barômetro do GY-87
- Reenvio automático de comando sem confirmação
- Alertas por deslocamento de frequência, modelos de anomalia/ML
- Múltiplos gateways, OTA de firmware, política de retenção do histórico

---

## 11. Decisões de segurança que permanecem

1. **O sistema não comanda a máquina industrial.** Só liga e desliga a amostragem do ESP32.
2. **"Desligar" é standby, não corte de energia.** O nó para de amostrar mas continua escutando o
   rádio e mandando heartbeat. Nó sem energia nunca mais é alcançado por rádio.

---

## 12. Limitações conhecidas (declare no relatório)

- Áudio em dBFS, não dB SPL: compara a máquina com ela mesma, não com norma de ruído.
- O microfone ouve o ambiente inteiro, inclusive as outras máquinas da oficina.
- MPU6050 é MEMS barato: banda até 500 Hz e ruído alto; não substitui acelerômetro industrial.
- Leq estimado por amostragem (256 ms a cada ~10 s).
- Sem retransmissão: pacote perdido é leitura perdida (o `seq` mostra quantas).
- Rádio half-duplex e sem coordenação: um comando enviado enquanto o nó transmite se perde.
- Broker e API sem autenticação — aceitável em rede local de laboratório, não em produção.
