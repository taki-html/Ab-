# Checklist técnico — V8 LoRa + MQTT

## Hardware e pinagem

### SX1276 em todos os ESP32
- VCC -> 3V3
- GND -> GND
- SCK -> GPIO18
- MISO -> GPIO19
- MOSI -> GPIO23
- NSS/CS -> GPIO13
- RST -> GPIO14
- DIO0 -> GPIO27
- Antena 915 MHz conectada antes de transmitir

O GPIO13 foi mantido como NSS para evitar GPIO5, que é pino de strapping no ESP32 clássico.

### Nó de ruído
- INMP441: WS=25, BCLK=26, SD=33, L/R=GND, VDD=3V3
- LCD: SDA=21, SCL=22
- Atenção: GPIO do ESP32 não é tolerante a 5 V. Se o backpack do LCD for alimentado em 5 V e puxar SDA/SCL para 5 V, usar level shifter/pull-ups adequados ou alimentar o backpack em 3,3 V quando compatível.

### Nó de vibração — ESP32 DevKit V1 30 pinos
- GY-86: SDA=21, SCL=22, VCC=3V3, GND=GND
- MPU6050 autodetecta 0x68/0x69
- Barômetro autodetecta BMP180/BMP085 ou MS5611 em 0x77/0x76
- Magnetômetro não é necessário nesta versão

## Protocolo LoRa
- SX1276 915 MHz
- SF7
- BW 125 kHz
- CR 4/5
- Sync word 0x12
- CRC físico LoRa + CRC32 de aplicação
- ACK contendo sequência, tipo, RSSI e SNR
- Retry com backoff aleatório
- Deduplicação por source + boot_id + seq
- Pacotes abaixo do limite de 255 bytes

## Nó de ruído
- Fs=32 kHz, FFT=2048, resolução=15,625 Hz
- janela Hann, remoção de DC e ponderação A no espectro
- dB(A) SLOW e LAeq
- segurança NR-15 só fica válida depois de calibração contra instrumento de referência
- dose/limite/EPI não são marcados como válidos usando apenas estimativa do datasheet
- bandas espectrais possuem nomes explícitos no JSON

## Nó de vibração
- Fs=1 kHz, FFT=1024, resolução=0,9765625 Hz
- faixa analisada 5–180 Hz, coerente com a configuração do MPU6050
- RMS X/Y/Z e vetorial
- velocidade RMS estimada em mm/s no domínio da frequência
- deslocamento RMS estimado em µm no domínio da frequência
- 3 principais picos em Hz e RPM estimado
- baseline saudável salvo em NVS
- sem qualquer grandeza em dB

## Gateway / MQTT / banco
- Wi-Fi e MQTT separados da recepção LoRa por tarefa de rede
- JSON usa booleanos JSON reais (`true`/`false`) e `null` para valor indisponível
- tópicos separados por área/máquina
- MQTT QoS 1
- Last Will do gateway
- NTP recomeça quando o Wi-Fi volta
- backend Paho usa ACK manual somente depois do COMMIT no MySQL
- chave única device_id + boot_id + seq torna redelivery QoS1 idempotente sem atualizar linhas antigas
- payload inválido é rejeitado e não vira dado silenciosamente incorreto

## Testes matemáticos executados sem hardware
- Vibração senoidal 30 Hz / 0,1 g RMS: frequência detectada ~30,27 Hz, velocidade ~5,203 mm/s, deslocamento ~27,64 um; erro de deslocamento ~0,13% contra cálculo teórico.
- Ruído senoidal 1 kHz / RMS digital 0,01: métrica A ponderada ~0,009998 e frequência dominante 1000 Hz.
- Tabela NR-15 conferida nos pontos de fronteira, inclusive níveis intermediários usando o nível imediatamente superior.
- 1 h a 90 dB(A) produz 25% de dose no modelo implementado.

## Limitações que ainda exigem teste físico
- Não houve compilação real no Arduino IDE nesta revisão: validar com ESP32 Core 3.x e bibliotecas listadas.
- Calibrar o INMP441 contra instrumento de referência antes de usar resultados de segurança.
- Valores de vibração do MPU6050 são de protótipo/monitoramento de tendência, não substituem analisador industrial certificado.
- A fila do gateway ainda é RAM; perda de energia depois do ACK LoRa e antes do MQTT pode perder um registro. Para produção, usar spool persistente.
- Porta MQTT 1883 sem TLS é adequada apenas para laboratório/rede isolada; produção deve usar autenticação/TLS.
