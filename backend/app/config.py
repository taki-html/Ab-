"""Configuração por variável de ambiente. Os padrões valem dentro do compose."""
import os

MQTT_HOST = os.getenv("MQTT_HOST", "mosquitto")
MQTT_PORT = int(os.getenv("MQTT_PORT", "1883"))
MQTT_TOPIC = os.getenv("MQTT_TOPIC", "fabrica/#")
MQTT_CLIENT_ID = os.getenv("MQTT_CLIENT_ID", "pa2022-backend")
# Vazio = broker sem senha (laboratório). No servidor online, vem do .env.
MQTT_USER = os.getenv("MQTT_USER", "")
MQTT_PASS = os.getenv("MQTT_PASS", "")

DB_HOST = os.getenv("DB_HOST", "mysql")
DB_PORT = int(os.getenv("DB_PORT", "3306"))
DB_NAME = os.getenv("DB_NAME", "audio_industrial")
DB_USER = os.getenv("DB_USER", "root")
DB_PASS = os.getenv("DB_PASS", "pa2022")

EXPECTED_SCHEMA = 9        # protocolo do firmware V8.1
NODE_ONLINE_SECONDS = 20   # ~3 intervalos de pacote (§7)
GATEWAY_ONLINE_SECONDS = 75
LOSS_WINDOW_HOURS = 24
EVENTS_WINDOW_DAYS = 7
