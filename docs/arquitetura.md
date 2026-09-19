# PA20-22 — Arquitetura MVP (Fonte Única de Verdade)

> Versão 3. Projeto de aprendizado: o objetivo é entender MQTT, LoRa, Docker e a integração
> firmware ↔ backend ↔ front. Prioridade é funcionar de ponta a ponta, não ser completo.
> Toda decisão aqui foi tomada para **remover** trabalho. O que ficou de fora está no §8.

---

## 1. Escopo

**Um** nó de campo, **um** gateway, **um** sensor, **um** comando, **um** gráfico.

| Item | Decisão |
|---|---|
| Nó de campo | ESP32 + ADXL345 + LoRa, C++ |
| Sensor | Só vibração. Microfone fora do MVP |
| Gateway | ESP32 + LoRa + Wi-Fi, ponte burra |
| LoRa | Ponto a ponto, biblioteca `LoRa` (Sandeep Mistry). **Sem LoRaWAN, sem TTN** |
| Broker | Mosquitto em Docker |
| Backend | **Um** processo Python: FastAPI + paho-mqtt |
| Banco | MySQL em Docker, 2 tabelas |
| Front | React + Recharts, polling. Sem WebSocket |
| Comando | Só liga/desliga a amostragem |

---

## 2. O parâmetro que simplifica tudo

| Parâmetro | Valor | Consequência |
|---|---|---|
| `fs` | 800 Hz | ODR nativa do ADXL345, sem timer customizado |
| `N` | 64 amostras | 80 ms de janela |
| Formato | `int16` | **128 bytes → cabe em um frame LoRa** |
| Intervalo | 10 s | Airtime folgado |
| Resultado | Δf = 12,5 Hz, Nyquist 400 Hz | Suficiente para ver harmônico de rotação |

Um pacote é uma janela. **Não existe fragmentação, nem `winId`, nem remontagem, nem timeout de
janela incompleta.** Se um pacote se perder, perde-se uma leitura e a próxima chega em 10 s.

---

## 3. Fluxo

```
ESP32 nó ──LoRa──> ESP32 gateway ──MQTT──> Mosquitto ──> Python (FFT) ──> MySQL
                                                              │
                                                         REST (FastAPI)
                                                              │
                                                    React (polling 2s)
```

O comando volta pelo mesmo caminho: React → POST → Python publica MQTT → gateway → LoRa → nó.

---

## 4. Contratos

**Dois tópicos. Só isso.**

| Tópico | Sentido |
|---|---|
| `pa2022/telemetry` | Gateway → Backend |
| `pa2022/cmd` | Backend → Gateway |

**Telemetria**
```json
{ "nodeId": "n1", "fs": 800, "sampling": true, "data": [ -12, 47, 133, "..." ] }
```
64 inteiros em `data`. Sem timestamp: quem carimba é o backend. O campo `sampling` é o estado
atual do nó — é assim que o front sabe se o comando pegou, sem máquina de estados de ACK.

**Comando**
```json
{ "nodeId": "n1", "sampling": false }
```

---

## 5. Backend — um arquivo, um processo

```python
mqtt.loop_start()          # thread própria, não bloqueia
# on_message: rfft(hann * data) -> INSERT
# FastAPI: GET /api/readings, GET /api/nodes, POST /api/nodes/{id}/toggle
```

`paho-mqtt` com `loop_start()` roda em thread separada dentro do mesmo processo do FastAPI.
Não são dois serviços, não é asyncio, não precisa de fila.

**Endpoints**

| Rota | Faz |
|---|---|
| `GET /api/readings?limit=50` | Últimas leituras com espectro |
| `GET /api/nodes` | Estado e `last_seen` dos nós |
| `POST /api/nodes/{id}/toggle` | Publica comando no MQTT |

---

## 6. Banco — duas tabelas

```sql
CREATE TABLE node (
  id VARCHAR(16) PRIMARY KEY,
  sampling BOOLEAN,
  last_seen DATETIME
);

CREATE TABLE reading (
  id INT AUTO_INCREMENT PRIMARY KEY,
  node_id VARCHAR(16),
  ts DATETIME,
  spectrum JSON,            -- [{"hz":12.5,"amp":0.31}, ...] 33 bins
  INDEX (node_id, ts)
);
```

O espectro inteiro cabe em uma coluna JSON. Sem tabela de bins, sem tabela de picos, sem join.

---

## 7. Ordem de construção

Cada etapa é testável sozinha. **O hardware entra só na etapa 5** — backend e front ficam prontos
antes de qualquer solda.

| # | Etapa | Como sabe que funcionou |
|---|---|---|
| 0 | `docker compose up` com Mosquitto | `mosquitto_pub` e `mosquitto_sub` conversam no terminal |
| 1 | Python assina o tópico e imprime | Mensagem do terminal aparece no log do Python |
| 2 | Script `fake_node.py` publica uma senoide de 100 Hz | FFT imprime pico em ~100 Hz — **valida a matemática com sinal conhecido** |
| 3 | MySQL no compose + INSERT | `SELECT` mostra as leituras |
| 4 | FastAPI + React com gráfico | Senoide falsa aparece no navegador |
| 5 | Nó e gateway trocam "hello" por LoRa | Gateway imprime o pacote, sem sensor ainda |
| 6 | ADXL345 no nó, payload real | Gráfico mostra vibração real |
| 7 | Comando liga/desliga | Botão no React para e retoma o fluxo |

A etapa 2 é a mais importante: se a FFT não acha o pico de uma senoide conhecida, o problema é seu
código, não o rádio. Depure a matemática antes de acusar o hardware.

---

## 8. Fora do MVP (registrado, não implementado)

Ideias descartadas por complexidade, guardadas caso sobre tempo:

- Microfone INMP441 e análise de ruído
- Janelas maiores (256 amostras) com fragmentação em múltiplos frames
- Múltiplos nós e `SET_TARGET` para alternar máquina monitorada
- Regras, limiares e alertas automáticos
- WebSocket no lugar de polling
- Máquina de estados de comando (`PENDING`/`SENT`/`ACKED`/`TIMEOUT`)
- Autenticação e papéis de usuário
- App mobile
- OTA de firmware
- Política de retenção do histórico

---

## 9. Decisões de segurança que permanecem

Mesmo no MVP, duas coisas não são negociáveis:

1. **O sistema não comanda a máquina industrial.** Só liga e desliga a amostragem do ESP32.
2. **"Desligar" é standby, não corte de energia.** O nó para de amostrar mas continua escutando a
   janela de RX. Nó sem energia nunca mais é alcançado por rádio.

---

## 10. Limitações conhecidas (declare no relatório)

- Δf de 12,5 Hz e banda até 400 Hz: mostra harmônico de rotação, não diagnostica rolamento.
- ADXL345 é MEMS de baixo g, não substitui acelerômetro piezoelétrico industrial.
- Sem retransmissão: pacote perdido é leitura perdida.
- Broker e API sem autenticação — aceitável em rede local de laboratório, não em produção.
