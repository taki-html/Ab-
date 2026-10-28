# HANDOFF — NoiseGuard V3 (INMP441 + ESP-NOW)

## Fonte oficial

- TX: `arduino_ide/Transmissor_INMP441_ESPNOW/`
- RX: `arduino_ide/Receptor_ESPNOW/`
- Backend: `backend/php/ingest.php`
- Banco: `backend/sql/schema.sql`

## Fluxo

`INMP441 -> ESP32 TX -> ESP-NOW -> ESP32 RX -> HTTPS -> PHP -> MySQL`

## Decisões

- TX sem IP e sem senha do Wi-Fi;
- TX descobre somente o canal pelo SSID do AP do RX;
- RX pode usar IP fixo `192.168.137.119`;
- pacote binário entre ESPs;
- JSON apenas do RX para o PHP;
- CRC de pacote + CRC lógico do evento;
- ACK após enfileirar no RX;
- NTP no RX, sincronização do TX por ESP-NOW;
- `adc_*` no backend = RMS INMP441 por compatibilidade;
- KY-037/PlatformIO/HTTP local = legado.

## Próximas etapas

1. testar MAC/canal e ACK em bancada;
2. coletar RMS ambiente/máquina para ajustar START/END;
3. calibrar dB com sonômetro;
4. adicionar fila persistente no RX;
5. ativar TLS com CA;
6. testar múltiplos TX no mesmo gateway.
