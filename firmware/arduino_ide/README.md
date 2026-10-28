# Arduino IDE — firmwares NoiseGuard

## V3 oficial

### `Transmissor_INMP441_ESPNOW`

- 1× INMP441 I2S;
- RMS com remoção de DC;
- início por debounce e fim por silêncio;
- duração fechada no **último som válido**, sem somar artificialmente o tempo de confirmação de silêncio;
- fila FreeRTOS;
- ESP-NOW com CRC, ACK, retry e redescoberta de canal;
- horário sincronizado pelo receptor;
- LCD 16×2.

Antes de compilar, copie `secrets.example.h` para `secrets.h`.

### `Receptor_ESPNOW`

- conecta ao Wi-Fi;
- IP fixo configurável (padrão do protótipo: `192.168.137.119`);
- ESP-NOW no mesmo canal do AP;
- valida CRC do pacote e CRC lógico do evento;
- detecta duplicatas recentes;
- responde ACK após enfileirar;
- tarefa independente envia JSON ao PHP por HTTPS com retry;
- NTP do RX sincroniza o TX por ESP-NOW.

Antes de compilar, copie `secrets.example.h` para `secrets.h`.

## Ligações INMP441 → ESP32 TX

| INMP441 | ESP32 |
|---|---|
| VDD | 3V3 |
| GND | GND |
| L/R | GND (canal esquerdo) |
| WS / LRCL | GPIO 25 |
| SCK / BCLK | GPIO 26 |
| SD / DOUT | GPIO 33 |

## LCD I2C 16×2

| LCD | ESP32 TX |
|---|---|
| SDA | GPIO 21 |
| SCL | GPIO 22 |
| VCC | conforme seu módulo (normalmente 5 V) |
| GND | GND |

## Legado

- `Transmissor_INMP441/`: versão HTTP anterior à V3.
- `Receptor_JSON/`: receptor HTTP antigo; mantido apenas como referência.
- `Transmissor_KY037/`: sensor analógico antigo.

Não misture um transmissor V3 ESP-NOW com o receptor HTTP legado.
