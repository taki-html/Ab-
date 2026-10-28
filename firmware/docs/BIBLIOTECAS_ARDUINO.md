# Bibliotecas no Arduino IDE — V7

1. Instale/atualize **esp32 by Espressif Systems** (Core 3.x).
2. Instale **LoRa by Sandeep Mistry**.
3. Instale **LiquidCrystal_I2C** para o LCD do nó de ruído.
4. Instale **PubSubClient by Nick O'Leary** para o gateway MQTT.

O GY-86 não precisa de biblioteca externa nesta versão:
- MPU6050: acesso direto por registradores com `Wire`;
- BMP180/BMP085: driver `Bmp180.cpp` incluído no sketch;
- magnetômetro: detectado no scanner I2C, reservado para etapa futura.

Bibliotecas como `WiFi`, `Wire`, `SPI`, `Preferences` e `time` vêm com o core ESP32.
