# Bibliotecas no Arduino IDE — V8.1

1. Instale/atualize **esp32 by Espressif Systems** (Core 3.x).
2. Instale **LoRa by Sandeep Mistry**.
3. Instale **LiquidCrystal_I2C** para o LCD do nó de ruído.
4. Instale **MQTT by Joel Gaehwiler (256dpi)**, versão **2.5.2 ou superior**, no gateway.
5. Instale **ArduinoJson by Benoit Blanchon 7.x** no gateway.

> A V8 não usa mais PubSubClient. O gateway publica as medições com MQTT QoS 1.

O GY-86 não precisa de biblioteca externa nesta versão:
- MPU6050: acesso direto por registradores com `Wire`, autodetectando 0x68/0x69;
- barômetro: driver interno autodetecta **MS5611** ou **BMP180/BMP085**;
- magnetômetro: não é usado na análise de vibração desta versão.

Bibliotecas como `WiFi`, `Wire`, `SPI`, `Preferences`, `ESP_I2S` e `time` vêm com o core ESP32.
