# PA20-22 — Monitoramento de máquinas (LoRa → MQTT → Web)

Monorepo do projeto. A arquitetura completa está em [`docs/arquitetura.md`](docs/arquitetura.md)
— é a fonte única de verdade. O `docs/Estudo_Fourier.pdf` é anterior e está desatualizado.

## Estado

Em construção, etapa por etapa (ver §9 da arquitetura).

| # | Etapa | Estado |
|---|---|---|
| 0 | Documentação v4 | feito |
| 1 | Mosquitto no compose | — |
| 2 | Backend Node.js + nó falso | — |
| 3 | MySQL | — |
| 4 | API REST | — |
| 5 | Dashboard | — |
| 6 | Comando liga/desliga | — |
| 7 | Linha de base e alertas | — |
| 8 | App Android | — |
| 9 | Firmware real | aguardando o commit do firmware |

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
