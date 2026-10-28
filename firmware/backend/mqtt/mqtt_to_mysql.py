import json
import os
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

DB_CONFIG = {
    "host": os.getenv("DB_HOST", "127.0.0.1"),
    "port": int(os.getenv("DB_PORT", "3306")),
    "database": os.getenv("DB_NAME", "audio_industrial"),
    "user": os.getenv("DB_USER", "root"),
    "password": os.getenv("DB_PASS", ""),
}

INSERT_SQL = """
INSERT INTO sensor_measurements (
  sensor_type, device_id, gateway_id, node_id, area_id, machine_id, seq,
  timestamp_unix, timestamp_utc,
  spl_dba_slow, laeq_dba, max_dba, nr15_dose_pct,
  max_exposure_minutes, remaining_minutes, required_attenuation_db,
  protector_nrrsf_db, estimated_protected_dba, exposure_status,
  protector_status, calibration_source,
  rms_x_g, rms_y_g, rms_z_g, rms_vector_g, rms_vector_m_s2, peak_g,
  velocity_rms_mm_s_est, displacement_rms_um_est, dominant_frequency_hz,
  peak_2_frequency_hz, peak_3_frequency_hz, dominant_rpm_est,
  crest_factor, dominant_axis, condition_status,
  ambient_temperature_c, pressure_hpa,
  radio_rssi_dbm, radio_snr_db, transport, mqtt_topic, raw_json
) VALUES (
  %(sensor_type)s, %(device_id)s, %(gateway_id)s, %(node_id)s, %(area_id)s, %(machine_id)s, %(seq)s,
  %(timestamp_unix)s, %(timestamp_utc)s,
  %(spl_dba_slow)s, %(laeq_dba)s, %(max_dba)s, %(nr15_dose_pct)s,
  %(max_exposure_minutes)s, %(remaining_minutes)s, %(required_attenuation_db)s,
  %(protector_nrrsf_db)s, %(estimated_protected_dba)s, %(exposure_status)s,
  %(protector_status)s, %(calibration_source)s,
  %(rms_x_g)s, %(rms_y_g)s, %(rms_z_g)s, %(rms_vector_g)s, %(rms_vector_m_s2)s, %(peak_g)s,
  %(velocity_rms_mm_s_est)s, %(displacement_rms_um_est)s, %(dominant_frequency_hz)s,
  %(peak_2_frequency_hz)s, %(peak_3_frequency_hz)s, %(dominant_rpm_est)s,
  %(crest_factor)s, %(dominant_axis)s, %(condition_status)s,
  %(ambient_temperature_c)s, %(pressure_hpa)s,
  %(radio_rssi_dbm)s, %(radio_snr_db)s, %(transport)s, %(mqtt_topic)s, %(raw_json)s
)
ON DUPLICATE KEY UPDATE
  timestamp_unix=VALUES(timestamp_unix),
  timestamp_utc=VALUES(timestamp_utc),
  radio_rssi_dbm=VALUES(radio_rssi_dbm),
  radio_snr_db=VALUES(radio_snr_db),
  mqtt_topic=VALUES(mqtt_topic),
  raw_json=VALUES(raw_json)
"""


def as_utc_datetime(value):
    if not value:
        return None
    try:
        return datetime.fromtimestamp(int(value), tz=timezone.utc).replace(tzinfo=None)
    except (TypeError, ValueError, OSError):
        return None


def row_from_payload(payload, topic):
    keys = [
        "sensor_type", "device_id", "gateway_id", "node_id", "area_id", "machine_id", "seq",
        "timestamp_unix", "spl_dba_slow", "laeq_dba", "max_dba", "nr15_dose_pct",
        "max_exposure_minutes", "remaining_minutes", "required_attenuation_db",
        "protector_nrrsf_db", "estimated_protected_dba", "exposure_status",
        "protector_status", "calibration_source",
        "rms_x_g", "rms_y_g", "rms_z_g", "rms_vector_g", "rms_vector_m_s2", "peak_g",
        "velocity_rms_mm_s_est", "displacement_rms_um_est", "dominant_frequency_hz",
        "peak_2_frequency_hz", "peak_3_frequency_hz", "dominant_rpm_est",
        "crest_factor", "dominant_axis", "condition_status",
        "ambient_temperature_c", "pressure_hpa",
        "radio_rssi_dbm", "radio_snr_db", "transport",
    ]
    row = {key: payload.get(key) for key in keys}
    row["timestamp_utc"] = as_utc_datetime(payload.get("timestamp_unix"))
    row["mqtt_topic"] = topic
    row["raw_json"] = json.dumps(payload, ensure_ascii=False, separators=(",", ":"))
    return row


def save_measurement(payload, topic):
    if payload.get("sensor_type") not in {"NOISE", "VIBRATION"}:
        return
    conn = mysql.connector.connect(**DB_CONFIG)
    try:
        cur = conn.cursor()
        cur.execute(INSERT_SQL, row_from_payload(payload, topic))
        conn.commit()
        cur.close()
    finally:
        conn.close()


def on_connect(client, userdata, flags, reason_code, properties):
    print(f"[MQTT] conectado: {reason_code}; subscribe={MQTT_TOPIC}")
    client.subscribe(MQTT_TOPIC, qos=0)


def on_message(client, userdata, msg):
    try:
        payload = json.loads(msg.payload.decode("utf-8"))
        save_measurement(payload, msg.topic)
        print(
            f"[DB] OK topic={msg.topic} sensor={payload.get('sensor_type')} "
            f"node={payload.get('node_id')} seq={payload.get('seq')}"
        )
    except Exception as exc:
        print(f"[ERRO] topic={msg.topic}: {exc}")


def main():
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="noiseguard-db-subscriber")
    if MQTT_USER:
        client.username_pw_set(MQTT_USER, MQTT_PASS)
    client.on_connect = on_connect
    client.on_message = on_message
    print(f"[MQTT] conectando em {MQTT_HOST}:{MQTT_PORT}")
    client.connect(MQTT_HOST, MQTT_PORT, keepalive=30)
    client.loop_forever()


if __name__ == "__main__":
    main()
