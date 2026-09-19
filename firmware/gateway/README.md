# Gateway (ESP32 + LoRa + WiFi)

Ainda não implementado. Entra na etapa 5 do plano.

**O que faz**

- Recebe frame LoRa, monta o JSON e publica em `pa2022/telemetry`.
- Assina `pa2022/cmd` e retransmite o comando por LoRa.
- Nenhuma lógica além disso: não calcula, não guarda, não decide.

**Atenção:** o broker não é `localhost`. É o IP do laptop na rede local
(`ipconfig` / `ip addr`). Bibliotecas: `LoRa` e `PubSubClient`.
