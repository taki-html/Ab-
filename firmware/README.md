# Firmware (ESP32, C++)

Três placas: nó 1 (INMP441), nó 2 (GY-87) e gateway. O contrato completo está em
[`docs/arquitetura.md`](../docs/arquitetura.md) — este arquivo é só o checklist.

## O que o backend espera

- [ ] Rádio igual nos três: 915 MHz, SF7, 125 kHz, CR 4/5, sync word `0x12` (§6)
- [ ] Um pacote LoRa ≤ 255 bytes, sem fragmentação (§6)
- [ ] Gateway publica exatamente o JSON do §5 em `pa2022/telemetry` e `pa2022/status`
- [ ] Gateway acrescenta `rssi` e `snr` de cada pacote recebido
- [ ] Nó manda `seq` crescente em todo pacote
- [ ] Nó em RX contínuo; comando recebido → aplica e manda status na hora
- [ ] Nó pausado manda status (heartbeat) a cada 10 s
- [ ] Intervalo entre pacotes com atraso aleatório de 0–1 s
- [ ] Picos por máximo local, não os 5 maiores bins (§8)
- [ ] Modo debug que imprime as amostras brutas na serial
- [ ] Credenciais do Wi-Fi fora do repositório (ex. `secrets.h` no `.gitignore`)

## Validação

Antes de ligar ao rádio: tom de 440 Hz e 880 Hz no INMP441, 100 Hz no GY-87, pico conferido na
serial (§9). O `backend/tools/fake-node.js` roda a mesma FFT — use como referência.
