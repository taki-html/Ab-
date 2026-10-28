# Revisão V7 — LoRa, FFT e MQTT

## Mudanças principais

1. A comunicação entre os três ESP32 permanece em **LoRa SX1276 915 MHz**.
2. O nó de vibração não usa dB. Ele envia `g`, `m/s²`, velocidade RMS estimada em `mm/s`, deslocamento RMS estimado em `µm`, FFT/Hz, três picos principais, RPM, fator de crista e condição.
3. O deslocamento é calculado no domínio da frequência, usando a relação `X(f)=A(f)/(2πf)^2`, evitando dupla integração direta no tempo. Frequências abaixo de 10 Hz não entram na estimativa de deslocamento para reduzir deriva.
4. O baseline da máquina saudável passou a considerar velocidade, deslocamento, frequência dominante e distribuição espectral.
5. O nó de ruído continua sendo o único nó com `dB(A)`, `LAeq`, máximo, FFT/Hz, dose/tempo e indicação de proteção.
6. O gateway não executa FFT. Ele valida o pacote LoRa, identifica o sensor, adiciona RSSI/SNR/timestamp e publica JSON via MQTT.
7. Tópicos MQTT separados diferenciam ambiente e máquina.
8. O gateway mantém IP fixo `192.168.137.119` e usa broker padrão de teste `192.168.137.1:1883`.
9. Foi adicionado subscriber Python MQTT -> MySQL e schema V7.
10. O protocolo binário LoRa foi elevado para V7 e continua com CRC32, ACK e sequência.

## Observação metrológica

As estimativas de velocidade e deslocamento obtidas do MPU6050 são adequadas para protótipo e análise comparativa/baseline. Para diagnóstico normativo ou metrológico, o conjunto deve ser validado contra instrumento de referência e a faixa de frequência da aplicação.
