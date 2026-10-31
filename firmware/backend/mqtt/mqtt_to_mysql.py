import json
import os
import queue
import threading
import time
from datetime import datetime, timezone

import mysql.connector
from dotenv import load_dotenv
import paho.mqtt.client as mqtt

load_dotenv()

MQTT_HOST = os.getenv("MQTT_HOST", "127.0.0.1")
MQTT_PORT = int(os.getenv("MQTT_PORT", "1883"))
MQTT_USER = os.getenv("MQTT_USER", "")
MQTT_PASS = os.getenv("MQTT_PASS", "")
MQTT_TOPIC = os.getenv("MQTT_TOPIC", "fabrica/#")
MQTT_CLIENT_ID = os.getenv("MQTT_CLIENT_ID", "noiseguard-db-subscriber")
EXPECTED_SCHEMA = 9

DB_CONFIG = {
    "host": os.getenv("DB_HOST", "127.0.0.1"),
    "port": int(os.getenv("DB_PORT", "3306")),
    "database": os.getenv("DB_NAME", "audio_industrial"),
    "user": os.getenv("DB_USER", "root"),
    "password": os.getenv("DB_PASS", ""),
}

DB_QUEUE_MAX = int(os.getenv("DB_QUEUE_MAX", "1000"))
DB_QUEUE: queue.Queue[tuple[dict, str, int, int]] = queue.Queue(maxsize=DB_QUEUE_MAX)
MQTT_CLIENT = None

INSERT_SQL = """
INSERT INTO sensor_measurements (
  schema_version, sensor_type, device_id, gateway_id, node_id, boot_id, area_id, machine_id, seq, shift_id,
  timestamp_unix, timestamp_utc, timestamp_valid,
  spl_dba_slow, laeq_dba, max_dba, nr15_dose_pct,
  max_exposure_minutes, remaining_minutes, required_attenuation_db,
  protector_nrrsf_db, estimated_protected_dba, exposure_status,
  protector_status, calibration_source, calibration_valid, safety_valid,
  noise_band_31_125_pct, noise_band_125_250_pct, noise_band_250_500_pct, noise_band_500_1000_pct,
  noise_band_1000_2000_pct, noise_band_2000_4000_pct, noise_band_4000_8000_pct, noise_band_8000_15000_pct,
  rms_x_g, rms_y_g, rms_z_g, rms_vector_g, rms_vector_m_s2, peak_g,
  velocity_rms_mm_s_est, displacement_rms_um_est, dominant_frequency_hz,
  peak_2_frequency_hz, peak_3_frequency_hz, dominant_rpm_est,
  crest_factor, dominant_axis, condition_status,
  vib_band_5_10_pct, vib_band_10_25_pct, vib_band_25_50_pct, vib_band_50_100_pct, vib_band_100_150_pct, vib_band_150_180_pct,
  ambient_temperature_c, pressure_hpa, environment_valid,
  radio_rssi_dbm, radio_snr_db, packet_crc_valid, transport, mqtt_topic, raw_json
) VALUES (
  %(schema_version)s, %(sensor_type)s, %(device_id)s, %(gateway_id)s, %(node_id)s, %(boot_id)s, %(area_id)s, %(machine_id)s, %(seq)s, %(shift_id)s,
  %(timestamp_unix)s, %(timestamp_utc)s, %(timestamp_valid)s,
  %(spl_dba_slow)s, %(laeq_dba)s, %(max_dba)s, %(nr15_dose_pct)s,
  %(max_exposure_minutes)s, %(remaining_minutes)s, %(required_attenuation_db)s,
  %(protector_nrrsf_db)s, %(estimated_protected_dba)s, %(exposure_status)s,
  %(protector_status)s, %(calibration_source)s, %(calibration_valid)s, %(safety_valid)s,
  %(noise_band_31_125_pct)s, %(noise_band_125_250_pct)s, %(noise_band_250_500_pct)s, %(noise_band_500_1000_pct)s,
  %(noise_band_1000_2000_pct)s, %(noise_band_2000_4000_pct)s, %(noise_band_4000_8000_pct)s, %(noise_band_8000_15000_pct)s,
  %(rms_x_g)s, %(rms_y_g)s, %(rms_z_g)s, %(rms_vector_g)s, %(rms_vector_m_s2)s, %(peak_g)s,
  %(velocity_rms_mm_s_est)s, %(displacement_rms_um_est)s, %(dominant_frequency_hz)s,
  %(peak_2_frequency_hz)s, %(peak_3_frequency_hz)s, %(dominant_rpm_est)s,
  %(crest_factor)s, %(dominant_axis)s, %(condition_status)s,
  %(vib_band_5_10_pct)s, %(vib_band_10_25_pct)s, %(vib_band_25_50_pct)s, %(vib_band_50_100_pct)s, %(vib_band_100_150_pct)s, %(vib_band_150_180_pct)s,
  %(ambient_temperature_c)s, %(pressure_hpa)s, %(environment_valid)s,
  %(radio_rssi_dbm)s, %(radio_snr_db)s, %(packet_crc_valid)s, %(transport)s, %(mqtt_topic)s, %(raw_json)s
)
"""


def as_utc_datetime(value):
    if not value:
        return None
    try:
        return datetime.fromtimestamp(int(value), tz=timezone.utc).replace(tzinfo=None)
    except (TypeError, ValueError, OSError):
        return None


def expected_topic(payload: dict) -> str:
    sensor_type = payload.get("sensor_type")
    if sensor_type == "NOISE":
        return f"fabrica/area/{int(payload['area_id']):02d}/ruido"
    if sensor_type == "VIBRATION":
        return f"fabrica/maquina/{int(payload['machine_id']):02d}/vibracao"
    raise ValueError("sensor_type invalido")


def validate_payload(payload: dict, topic: str) -> None:
    if not isinstance(payload, dict):
        raise ValueError("JSON raiz deve ser objeto")
    if payload.get("schema_version") != EXPECTED_SCHEMA:
        raise ValueError(f"schema_version esperado={EXPECTED_SCHEMA}, recebido={payload.get('schema_version')}")
    if payload.get("sensor_type") not in {"NOISE", "VIBRATION"}:
        raise ValueError("sensor_type invalido")
    for key in ("device_id", "gateway_id", "node_id", "boot_id", "seq", "transport", "packet_crc_valid"):
        if key not in payload:
            raise ValueError(f"campo obrigatorio ausente: {key}")
    if not isinstance(payload.get("packet_crc_valid"), bool) or payload["packet_crc_valid"] is not True:
        raise ValueError("packet_crc_valid deve ser true booleano")
    if not isinstance(payload.get("timestamp_valid"), bool):
        raise ValueError("timestamp_valid deve ser true/false booleano")
    if int(payload["node_id"]) <= 0 or int(payload["seq"]) <= 0:
        raise ValueError("node_id/seq invalidos")
    boot_id = payload.get("boot_id")
    if not isinstance(boot_id, str) or len(boot_id) != 16 or any(c not in "0123456789ABCDEFabcdef" for c in boot_id):
        raise ValueError("boot_id deve ser hexadecimal de 16 caracteres")
    if payload["sensor_type"] == "NOISE":
        if "area_id" not in payload:
            raise ValueError("area_id ausente")
        if not isinstance(payload.get("calibration_valid"), bool) or not isinstance(payload.get("safety_valid"), bool):
            raise ValueError("calibration_valid/safety_valid devem ser booleanos")
    else:
        if "machine_id" not in payload:
            raise ValueError("machine_id ausente")
        if not isinstance(payload.get("environment_valid"), bool):
            raise ValueError("environment_valid deve ser booleano")
    if topic != expected_topic(payload):
        raise ValueError(f"topico nao combina com payload: {topic}")


def row_from_payload(payload, topic):
    keys = [
        "schema_version", "sensor_type", "device_id", "gateway_id", "node_id", "boot_id", "area_id", "machine_id", "seq", "shift_id",
        "timestamp_unix", "timestamp_valid", "spl_dba_slow", "laeq_dba", "max_dba", "nr15_dose_pct",
        "max_exposure_minutes", "remaining_minutes", "required_attenuation_db",
        "protector_nrrsf_db", "estimated_protected_dba", "exposure_status",
        "protector_status", "calibration_source", "calibration_valid", "safety_valid",
        "noise_band_31_125_pct", "noise_band_125_250_pct", "noise_band_250_500_pct", "noise_band_500_1000_pct",
        "noise_band_1000_2000_pct", "noise_band_2000_4000_pct", "noise_band_4000_8000_pct", "noise_band_8000_15000_pct",
        "rms_x_g", "rms_y_g", "rms_z_g", "rms_vector_g", "rms_vector_m_s2", "peak_g",
        "velocity_rms_mm_s_est", "displacement_rms_um_est", "dominant_frequency_hz",
        "peak_2_frequency_hz", "peak_3_frequency_hz", "dominant_rpm_est",
        "crest_factor", "dominant_axis", "condition_status",
        "vib_band_5_10_pct", "vib_band_10_25_pct", "vib_band_25_50_pct", "vib_band_50_100_pct", "vib_band_100_150_pct", "vib_band_150_180_pct",
        "ambient_temperature_c", "pressure_hpa", "environment_valid",
        "radio_rssi_dbm", "radio_snr_db", "packet_crc_valid", "transport",
    ]
    row = {key: payload.get(key) for key in keys}
    row["timestamp_utc"] = as_utc_datetime(payload.get("timestamp_unix")) if payload.get("timestamp_valid") else None
    row["mqtt_topic"] = topic
    row["raw_json"] = json.dumps(payload, ensure_ascii=False, separators=(",", ":"))
    return row


def db_worker():
    conn = None
    while True:
        payload, topic, mid, qos = DB_QUEUE.get()
        backoff = 1
        saved = False
        while not saved:
            try:
                if conn is None or not conn.is_connected():
                    conn = mysql.connector.connect(**DB_CONFIG)
                else:
                    conn.ping(reconnect=True, attempts=3, delay=2)
                cur = conn.cursor()
                try:
                    cur.execute(INSERT_SQL, row_from_payload(payload, topic))
                    conn.commit()
                    saved = True
                    print(
                        f"[DB] OK topic={topic} sensor={payload['sensor_type']} "
                        f"node={payload['node_id']} boot={payload['boot_id']} seq={payload['seq']}"
                    )
                except mysql.connector.IntegrityError as exc:
                    if getattr(exc, "errno", None) == 1062:
                        # QoS1 pode redeliver o MESMO pacote. A chave device_id+boot_id+seq
                        # identifica exatamente a mesma medicao; nao atualizamos linha antiga.
                        conn.rollback()
                        saved = True
                        print(
                            f"[DB] DUPLICATA ignorada node={payload['node_id']} "
                            f"boot={payload['boot_id']} seq={payload['seq']}"
                        )
                    else:
                        raise
                finally:
                    cur.close()
            except Exception as exc:
                print(f"[DB][ERRO] topic={topic}: {exc}; nova tentativa em {backoff}s")
                try:
                    if conn is not None:
                        conn.close()
                except Exception:
                    pass
                conn = None
                time.sleep(backoff)
                backoff = min(backoff * 2, 30)

        # Com manual_ack=True, so confirmamos ao broker depois do COMMIT no MySQL.
        # Se o ACK falhar, o QoS1 pode redeliver; uq_device_boot_seq torna a gravacao idempotente.
        try:
            if qos > 0 and MQTT_CLIENT is not None:
                rc = MQTT_CLIENT.ack(mid, qos)
                print(f"[MQTT] ACK pos-DB mid={mid} qos={qos} rc={rc}")
        except Exception as exc:
            print(f"[MQTT][ACK ERRO] mid={mid}: {exc}; o broker pode redeliver e o banco deduplica")
        finally:
            DB_QUEUE.task_done()


def on_connect(client, userdata, flags, reason_code, properties):
    print(f"[MQTT] conectado: {reason_code}; subscribe={MQTT_TOPIC} QoS1")
    client.subscribe(MQTT_TOPIC, qos=1)


def on_message(client, userdata, msg):
    try:
        payload = json.loads(msg.payload.decode("utf-8"))
        validate_payload(payload, msg.topic)
        DB_QUEUE.put_nowait((payload, msg.topic, msg.mid, msg.qos))
        print(f"[MQTT] RX topic={msg.topic} node={payload['node_id']} boot={payload['boot_id']} seq={payload['seq']} qos={msg.qos} fila_db={DB_QUEUE.qsize()}")
        # Nao ACK aqui. O worker confirma somente depois do COMMIT no MySQL.
    except queue.Full:
        print(f"[ERRO] fila DB cheia; SEM ACK para permitir redelivery topic={msg.topic}")
    except Exception as exc:
        print(f"[ERRO] topic={msg.topic}: {exc}")
        # Payload invalido e' uma mensagem venenosa: ACK para nao redeliver infinitamente.
        try:
            if msg.qos > 0:
                client.ack(msg.mid, msg.qos)
        except Exception as ack_exc:
            print(f"[MQTT][ACK ERRO] payload invalido mid={msg.mid}: {ack_exc}")


def main():
    global MQTT_CLIENT
    threading.Thread(target=db_worker, name="mysql-writer", daemon=True).start()
    client = mqtt.Client(
        mqtt.CallbackAPIVersion.VERSION2,
        client_id=MQTT_CLIENT_ID,
        clean_session=False,
        protocol=mqtt.MQTTv311,
        manual_ack=True,
    )
    MQTT_CLIENT = client
    if MQTT_USER:
        client.username_pw_set(MQTT_USER, MQTT_PASS)
    client.on_connect = on_connect
    client.on_message = on_message
    client.reconnect_delay_set(min_delay=1, max_delay=30)
    print(f"[MQTT] conectando em {MQTT_HOST}:{MQTT_PORT} | cliente persistente={MQTT_CLIENT_ID}")
    client.connect(MQTT_HOST, MQTT_PORT, keepalive=30)
    client.loop_forever(retry_first_connection=True)


if __name__ == "__main__":
    main()
