"""Ingestão MQTT. Segue o firmware/backend/mqtt/mqtt_to_mysql.py do autor do firmware.

A mensagem só é confirmada ao broker depois de gravada: se o backend cair no meio, o broker
reentrega, e a chave única (device_id, boot_id, seq) transforma a reentrega em nada.
"""
import json
import queue
import threading
import time
from datetime import datetime, timezone

import paho.mqtt.client as mqtt
import pymysql

from . import config, db

GATEWAY_STATUS_TOPIC = "fabrica/gateway/+/status"
DUPLICATE_ENTRY = 1062

# Sem limite de tamanho: o broker só mantém 20 mensagens sem ACK por cliente, então
# com o banco fora a fila para de crescer sozinha e o resto espera no Mosquitto.
writes = queue.Queue()
client = None
gateway = {"status": None, "received_at": None, "received_monotonic": None}


def as_utc_datetime(unix_seconds):
    return datetime.fromtimestamp(int(unix_seconds), tz=timezone.utc).replace(tzinfo=None)


def expected_topic(payload):
    if payload["sensor_type"] == "NOISE":
        return f"fabrica/area/{int(payload['area_id']):02d}/ruido"
    return f"fabrica/maquina/{int(payload['machine_id']):02d}/vibracao"


def validate(payload, topic):
    if not isinstance(payload, dict):
        raise ValueError("JSON raiz deve ser objeto")
    if payload.get("schema_version") != config.EXPECTED_SCHEMA:
        raise ValueError(f"schema_version esperado={config.EXPECTED_SCHEMA}, recebido={payload.get('schema_version')}")
    if payload.get("sensor_type") not in ("NOISE", "VIBRATION"):
        raise ValueError("sensor_type inválido")
    for key in ("device_id", "gateway_id", "node_id", "boot_id", "seq", "transport"):
        if key not in payload:
            raise ValueError(f"campo obrigatório ausente: {key}")
    if payload.get("packet_crc_valid") is not True:
        raise ValueError("packet_crc_valid deve ser true")
    if not isinstance(payload.get("timestamp_valid"), bool):
        raise ValueError("timestamp_valid deve ser booleano")
    if int(payload["node_id"]) <= 0 or int(payload["seq"]) <= 0:
        raise ValueError("node_id ou seq inválido")
    boot_id = payload["boot_id"]
    if not isinstance(boot_id, str) or len(boot_id) != 16 or any(c not in "0123456789ABCDEFabcdef" for c in boot_id):
        raise ValueError("boot_id deve ser hexadecimal de 16 caracteres")
    if payload["sensor_type"] == "NOISE":
        booleans = ("calibration_valid", "safety_valid")
    else:
        booleans = ("environment_valid",)
    for key in booleans:
        if not isinstance(payload.get(key), bool):
            raise ValueError(f"{key} deve ser booleano")
    if topic != expected_topic(payload):
        raise ValueError(f"tópico não combina com o payload: {topic}")


def row_from_payload(payload, topic):
    row = {column: payload.get(column) for column in db.COLUMNS}
    row["timestamp_utc"] = as_utc_datetime(payload["timestamp_unix"]) if payload["timestamp_valid"] else None
    row["mqtt_topic"] = topic
    row["raw_json"] = json.dumps(payload, ensure_ascii=False, separators=(",", ":"))
    return row


def ack(msg):
    if msg.qos > 0:
        client.ack(msg.mid, msg.qos)


def save(conn, payload, msg):
    """Grava uma leitura. Erro de conexão sobe para o worker tentar de novo."""
    label = f"{payload['device_id']} boot={payload['boot_id']} seq={payload['seq']}"
    try:
        with conn.cursor() as cur:
            cur.execute(db.INSERT_SQL, row_from_payload(payload, msg.topic))
        print(f"[DB] gravado {label}")
    except pymysql.err.IntegrityError as exc:
        if exc.args[0] == DUPLICATE_ENTRY:
            print(f"[DB] duplicata ignorada {label}")
        else:
            print(f"[DB] leitura descartada {label}: {exc}")
    except pymysql.err.DataError as exc:
        # Repetir não adianta: o valor nunca vai caber, e travaria todas as leituras seguintes.
        print(f"[DB] leitura descartada {label}: {exc}")


def db_worker():
    conn = None
    while True:
        payload, msg = writes.get()
        backoff = 1
        while True:
            try:
                if conn is None:
                    conn = db.connect()
                save(conn, payload, msg)
                break
            except pymysql.err.Error as exc:
                print(f"[DB] sem conexão: {exc}; nova tentativa em {backoff} s")
                if conn is not None:
                    conn.close()
                conn = None
                time.sleep(backoff)
                backoff = min(backoff * 2, 30)
        ack(msg)


def handle_gateway_status(msg):
    gateway["status"] = json.loads(msg.payload)
    gateway["received_at"] = datetime.now(timezone.utc).replace(tzinfo=None)
    gateway["received_monotonic"] = time.monotonic()
    print(f"[MQTT] status do gateway: {gateway['status']}")


def gateway_snapshot():
    status = gateway["status"]
    if status is None:
        return {"status": None, "received_at": None, "age_s": None, "online": False}
    age_s = int(time.monotonic() - gateway["received_monotonic"])
    return {
        "status": status,
        "received_at": db.iso(gateway["received_at"]),
        "age_s": age_s,
        "online": status.get("online") is True and age_s < config.GATEWAY_ONLINE_SECONDS,
    }


def on_connect(client, userdata, flags, reason_code, properties):
    print(f"[MQTT] conectado ({reason_code}); assinando {config.MQTT_TOPIC} com QoS 1")
    client.subscribe(config.MQTT_TOPIC, qos=1)


def on_message(client, userdata, msg):
    try:
        if mqtt.topic_matches_sub(GATEWAY_STATUS_TOPIC, msg.topic):
            handle_gateway_status(msg)
            ack(msg)
            return
        payload = json.loads(msg.payload)
        validate(payload, msg.topic)
        print(f"[MQTT] {payload['sensor_type']} {payload['device_id']} seq={payload['seq']} RSSI={payload.get('radio_rssi_dbm')} dBm")
        writes.put((payload, msg))  # o ACK sai do worker, depois de gravar
    except (ValueError, KeyError, TypeError) as exc:
        # Payload inválido: confirma para o broker não reentregar para sempre.
        print(f"[MQTT] descartado {msg.topic}: {exc}")
        ack(msg)


def start():
    global client
    threading.Thread(target=db_worker, name="gravador-mysql", daemon=True).start()
    client = mqtt.Client(
        mqtt.CallbackAPIVersion.VERSION2,
        client_id=config.MQTT_CLIENT_ID,
        clean_session=False,  # o broker guarda o que chegar enquanto o backend estiver fora
        protocol=mqtt.MQTTv311,
        manual_ack=True,
    )
    if config.MQTT_USER:
        client.username_pw_set(config.MQTT_USER, config.MQTT_PASS)
    client.on_connect = on_connect
    client.on_message = on_message
    client.reconnect_delay_set(min_delay=1, max_delay=30)
    client.connect_async(config.MQTT_HOST, config.MQTT_PORT, keepalive=30)
    client.loop_start()  # thread própria, não bloqueia o FastAPI


def stop():
    client.loop_stop()
    client.disconnect()
