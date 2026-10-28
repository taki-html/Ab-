# PA20-22 — Monitoramento de máquinas (LoRa → MQTT → Web)

Monorepo do projeto. A arquitetura completa está em [`docs/arquitetura.md`](docs/arquitetura.md)
— é a fonte única de verdade. O `docs/Estudo_Fourier.pdf` é anterior e está desatualizado.

## Estado

Em construção, etapa por etapa (ver §9 da arquitetura).

| # | Etapa | Estado |
|---|---|---|
| 0 | Documentação v4 | feito |
| 1 | Mosquitto no compose | feito |
| 2 | Backend Node.js + nó falso | — |
| 3 | MySQL | — |
| 4 | API REST | — |
| 5 | Dashboard | — |
| 6 | Comando liga/desliga | — |
| 7 | Linha de base e alertas | — |
| 8 | App Android | — |
| 9 | Firmware real | aguardando o commit do firmware |

## Subir o ambiente

Precisa do Docker Desktop aberto.

```bash
docker compose up -d        # sobe em segundo plano
docker compose ps           # o que está rodando
docker compose logs -f      # acompanhar os logs (Ctrl+C sai)
docker compose down         # parar
```

## Espiar o MQTT

Não precisa instalar nada: os clientes `mosquitto_sub` e `mosquitto_pub` vêm dentro do container.

Terminal 1 — escuta tudo que começa com `pa2022/` (`#` é o curinga):

```bash
docker compose exec mosquitto mosquitto_sub -t 'pa2022/#' -v
```

Terminal 2 — publica uma mensagem:

```bash
docker compose exec mosquitto mosquitto_pub -t pa2022/telemetry -m 'ola do terminal 2'
```

(Evite JSON nesse comando no PowerShell do Windows: ele apaga as aspas de dentro e
`{"nodeId":"n1"}` chega como `{nodeId:n1}`. O JSON de verdade vem do nó falso, na etapa 2.)

A mensagem aparece no terminal 1. Quem publica não sabe quem escuta, e vice-versa — o broker
faz a ponte. É isso que deixa o gateway e o backend reiniciarem sem um afetar o outro.

Para uma interface gráfica, o [MQTT Explorer](https://mqtt-explorer.com/) conecta em
`localhost:1883`.

## Estrutura

```
infra/       configuração de Mosquitto e MySQL
backend/     API + cliente MQTT + regra de alerta (Node.js)
frontend/    dashboard React (vindo do the-hive)
firmware/    nós e gateway (ESP32, C++) — ver firmware/README.md
docs/        arquitetura e diagramas
```

## Endereços do broker (fonte de confusão nº 1)

| Quem conecta | Endereço |
|---|---|
| Backend (dentro do compose) | `mosquitto:1883` |
| Nó falso / MQTT Explorer (no laptop) | `localhost:1883` |
| ESP32 gateway (rede local) | IP do laptop, ex. `192.168.0.42:1883` (`ipconfig` mostra) |

No Windows, o firewall bloqueia o gateway na primeira vez: libere a porta 1883 na rede privada.
