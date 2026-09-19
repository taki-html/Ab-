# PA20-22 — Monitoramento de máquinas (LoRa → MQTT → FFT → Web)

Monorepo do projeto. Veja `docs/` para a arquitetura completa.

## Subir o ambiente

```bash
docker compose up --build
```

Sobe três containers: Mosquitto (1883), MySQL (3306) e a API (8000).
A primeira subida demora — o MySQL precisa criar o banco.

Confira: http://localhost:8000/docs (Swagger da API, dá para testar tudo
sem front nenhum).

## Ver dados sem hardware

Em outro terminal, no host:

```bash
pip install paho-mqtt numpy
python backend/tools/fake_node.py
```

Ele publica uma senoide de 100 Hz. Nos logs do backend
(`docker compose logs -f backend`) deve aparecer `pico em 100.0 Hz`.
**Se não aparecer 100, o problema é o código — não o rádio.**

## Estrutura

```
infra/       configuração de Mosquitto e MySQL
backend/     API + worker MQTT + FFT (Python)
frontend/    dashboard React
firmware/    nó de campo e gateway (ESP32, C++)
docs/        arquitetura e diagramas
```

## Comandos úteis

```bash
docker compose logs -f backend      # ver o processamento acontecendo
docker compose down                 # parar
docker compose down -v              # parar e APAGAR o banco
docker compose restart backend      # depois de mudar requirements
mosquitto_sub -h localhost -t 'pa2022/#' -v   # espiar o tráfego MQTT
```

## Endereços do broker (fonte de confusão nº 1)

| Quem conecta | Endereço |
|---|---|
| Backend (dentro do compose) | `mosquitto:1883` |
| fake_node.py / MQTT Explorer (host) | `localhost:1883` |
| ESP32 gateway (rede local) | IP do laptop, ex. `192.168.0.42:1883` |
