# PA20-22 — Monitoramento de máquinas (LoRa → MQTT → Web)

Monorepo do projeto. A arquitetura completa está em [`docs/arquitetura.md`](docs/arquitetura.md)
— é a fonte única de verdade. O `docs/Estudo_Fourier.pdf` é anterior e está desatualizado.

## Estado

Etapas da §9 da arquitetura:

| # | Etapa | Estado |
|---|---|---|
| 0 | Documentação v5 (adota o firmware V8.1) | feito |
| 1 | Mosquitto no compose | feito |
| 2 | Backend Python + nó falso | feito |
| 3 | MySQL | feito |
| 4 | API REST | feito |
| 5 | Dashboard | feito |
| 6 | App Android | compila; falta testar no celular, ver [App Android](#app-android) |
| 7 | Firmware real | V8.1 em `firmware/`; bloqueado por 2 bugs (§13 da arquitetura) |

## Subir o ambiente

Precisa do Docker Desktop aberto.

```bash
docker compose up -d --build   # sobe tudo; --build recompila backend e dashboard
docker compose ps              # o que está rodando
docker compose logs -f backend # acompanhar os logs (Ctrl+C sai)
docker compose down            # parar, mantendo o banco
docker compose down -v         # parar e APAGAR o banco
```

A primeira subida demora: baixa as imagens, compila o dashboard e cria o banco.

### Dois modos: laptop ou servidor online

O mesmo repositório roda nos dois lugares; muda só onde o gateway manda os dados.

| | Laptop (laboratório) | Servidor online (VM na AWS) |
|---|---|---|
| Como sobe | `docker compose up -d --build` | `bash deploy/setup.sh` na VM, ver [`deploy/README.md`](deploy/README.md) |
| Broker | sem senha | usuário e senha (gerados pelo script) |
| MySQL | porta 3306 aberta no laptop | só dentro do Docker |
| `MQTT_BROKER` do gateway | `192.168.137.1` | IP público da VM |
| Dashboard | `http://localhost:8000` | `http://IP_DA_VM:8000` |

Quem escolhe o modo é o arquivo `.env`: o `setup.sh` grava nele `COMPOSE_FILE`, que soma o
`docker-compose.prod.yml`. Sem `.env` (o caso do laptop), vale só o `docker-compose.yml`.
Não copie o `.env` da VM para o laptop.

Dashboard em <http://localhost:8000>. Ele e a API saem do mesmo container; a documentação da API
fica em <http://localhost:8000/docs>.

## Ver funcionando sem hardware

O nó falso publica no broker o mesmo JSON que o gateway publicaria:

```bash
docker compose exec backend python tools/fake-node.py
```

Leituras chegam a cada 5 s, a frequência dominante alterna entre 437,5 e 875 Hz (o teste de
440/880 Hz) e a vibração passa por Atenção e Anomalia a cada 2 min. `Ctrl+C` simula a queda do
gateway: o broker publica o Last Will e o painel mostra o gateway offline.

Para testar outros casos:

```bash
docker compose exec backend python tools/fake-node.py --sem-calibracao
docker compose exec backend python tools/fake-node.py --perda 0.1
docker compose exec backend python tools/fake-node.py --duplicar
```

Para mexer no dashboard com recarga automática (a API continua no container):

```bash
cd frontend
npm install
npm run dev
```

## Espiar o MQTT

Não precisa instalar nada: os clientes `mosquitto_sub` e `mosquitto_pub` vêm dentro do container.

Terminal 1 — escuta tudo que começa com `fabrica/` (`#` é o curinga):

```bash
docker compose exec mosquitto mosquitto_sub -t 'fabrica/#' -v
```

Terminal 2 — publica uma mensagem:

```bash
docker compose exec mosquitto mosquitto_pub -t fabrica/teste -m 'ola do terminal 2'
```

(Evite JSON nesse comando no PowerShell do Windows: ele apaga as aspas de dentro e
`{"node_id":1}` chega como `{node_id:1}`. O JSON de verdade vem do nó falso, na etapa 2.)

No servidor online o broker exige senha: acrescente `-u backend -P SENHA` aos dois comandos,
com a `MQTT_BACKEND_PASS` do `.env` da VM.

A mensagem aparece no terminal 1. Quem publica não sabe quem escuta, e vice-versa — o broker
faz a ponte. É isso que deixa o gateway e o backend reiniciarem sem um afetar o outro.

Para uma interface gráfica, o [MQTT Explorer](https://mqtt-explorer.com/) conecta em
`localhost:1883`.

## Estrutura

```
infra/       configuração de Mosquitto e MySQL
backend/     API + cliente MQTT (Python, FastAPI + paho-mqtt) e o nó falso em tools/
frontend/    dashboard React (vindo do the-hive), em abas: visão geral, vibração, ruído, sensores, eventos...
android/     app Android (WebView do dashboard)
firmware/    nós e gateway V8.1 (ESP32, Arduino IDE) — ver firmware/README.md
docs/        arquitetura e diagramas
```

`firmware/arduino_ide/` tem três sketches — `Transmissor_Ruido_INMP441_LORA`,
`Transmissor_Vibracao_GY86_LORA` e `Receptor_Gateway_LORA` — e os três têm que ser gravados na
mesma versão.

## App Android

Uma tela com o dashboard dentro de uma WebView. Abra a pasta `android/` no Android Studio e use
**Run** com o celular conectado por USB, ou gere o APK sem instalar nada além do Docker
(no PowerShell; o arquivo sai em `android/app/build/outputs/apk/debug/app-debug.apk`):

```bash
docker run --rm -v "${PWD}/android:/p" -w /p cimg/android:2025.04 ./gradlew assembleDebug --no-daemon
```

O endereço fica em
`android/app/src/main/res/values/strings.xml` (`dashboard_url`), e o padrão é o laptop no hotspot,
`http://192.168.137.1:8000`. O celular precisa estar conectado ao hotspot `Host_AB`.

## Endereços do broker (fonte de confusão nº 1)

O laptop compartilha a internet pelo hotspot do Windows (`Host_AB`). Nessa rede o laptop é
sempre `192.168.137.1` e o gateway usa IP fixo `192.168.137.119`.

| Quem conecta | Endereço |
|---|---|
| Backend (dentro do compose) | `mosquitto:1883` |
| Nó falso (dentro do container do backend) | `mosquitto:1883` |
| MQTT Explorer (no laptop) | `localhost:1883` |
| ESP32 gateway (hotspot) | `192.168.137.1:1883` (`MQTT_BROKER` no `secrets.h` do gateway) |
| ESP32 gateway (servidor online) | `IP_DA_VM:1883`, com `MQTT_USER`/`MQTT_PASS` do `deploy/setup.sh` |

No Windows, o firewall bloqueia o gateway e o celular na primeira vez: libere as portas 1883
(MQTT) e 8000 (dashboard) na rede privada.
Para ver se o gateway está vivo: `http://192.168.137.119/health`.
