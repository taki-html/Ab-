"""Acesso ao MySQL. O schema é o do firmware, usado sem alteração."""
import json

import pymysql
from pymysql.cursors import DictCursor

from . import config

COLUMNS = [
    "schema_version", "sensor_type", "device_id", "gateway_id", "node_id", "boot_id", "area_id", "machine_id",
    "seq", "shift_id", "timestamp_unix", "timestamp_utc", "timestamp_valid",
    "spl_dba_slow", "laeq_dba", "max_dba", "nr15_dose_pct",
    "max_exposure_minutes", "remaining_minutes", "required_attenuation_db",
    "protector_nrrsf_db", "estimated_protected_dba", "exposure_status",
    "protector_status", "calibration_source", "calibration_valid", "safety_valid",
    "noise_band_31_125_pct", "noise_band_125_250_pct", "noise_band_250_500_pct", "noise_band_500_1000_pct",
    "noise_band_1000_2000_pct", "noise_band_2000_4000_pct", "noise_band_4000_8000_pct", "noise_band_8000_15000_pct",
    "rms_x_g", "rms_y_g", "rms_z_g", "rms_vector_g", "rms_vector_m_s2", "peak_g",
    "velocity_rms_mm_s_est", "displacement_rms_um_est", "dominant_frequency_hz",
    "peak_2_frequency_hz", "peak_3_frequency_hz", "dominant_rpm_est",
    "crest_factor", "dominant_axis", "condition_status",
    "vib_band_5_10_pct", "vib_band_10_25_pct", "vib_band_25_50_pct",
    "vib_band_50_100_pct", "vib_band_100_150_pct", "vib_band_150_180_pct",
    "ambient_temperature_c", "pressure_hpa", "environment_valid",
    "radio_rssi_dbm", "radio_snr_db", "packet_crc_valid", "transport", "mqtt_topic", "raw_json",
]

INSERT_SQL = (
    f"INSERT INTO sensor_measurements ({', '.join(COLUMNS)}) "
    f"VALUES ({', '.join(f'%({c})s' for c in COLUMNS)})"
)

# A trava do §8: ruído só mostra o status do nó com safety_valid verdadeiro.
STATUS_SQL = """
  CASE WHEN sensor_type = 'NOISE'
       THEN IF(safety_valid = 1, exposure_status, 'NAO_CALIBRADO')
       ELSE COALESCE(condition_status, 'SEM_BASELINE') END
"""


def connect():
    # O container do MySQL já roda em UTC; o init_command garante isso mesmo fora dele.
    return pymysql.connect(
        host=config.DB_HOST,
        port=config.DB_PORT,
        user=config.DB_USER,
        password=config.DB_PASS,
        database=config.DB_NAME,
        charset="utf8mb4",
        cursorclass=DictCursor,
        autocommit=True,
        init_command="SET time_zone = '+00:00'",
    )


def iso(value):
    return value.isoformat() + "Z" if value else None


def list_nodes():
    latest_sql = f"""
      SELECT m.id, m.device_id, m.sensor_type, m.shift_id, m.raw_json,
             COALESCE(m.timestamp_utc, m.created_at) AS ts,
             {STATUS_SQL} AS status,
             TIMESTAMPDIFF(SECOND, m.created_at, NOW()) AS age_s
      FROM sensor_measurements m
      JOIN (SELECT MAX(id) AS id FROM sensor_measurements GROUP BY device_id) l ON l.id = m.id
      ORDER BY m.sensor_type, m.device_id
    """
    # Buracos em seq só contam dentro do mesmo boot_id: ao religar, seq pula até 256 de propósito.
    loss_sql = """
      SELECT device_id, SUM(received) AS received, SUM(span - received) AS lost
      FROM (
        SELECT device_id, boot_id, COUNT(*) AS received, MAX(seq) - MIN(seq) + 1 AS span
        FROM sensor_measurements
        WHERE created_at >= NOW() - INTERVAL %s HOUR
        GROUP BY device_id, boot_id
      ) por_boot
      GROUP BY device_id
    """
    with connect() as conn, conn.cursor() as cur:
        cur.execute(latest_sql)
        latest = cur.fetchall()
        cur.execute(loss_sql, (config.LOSS_WINDOW_HOURS,))
        loss = {row["device_id"]: row for row in cur.fetchall()}

    nodes = []
    for row in latest:
        payload = json.loads(row["raw_json"])
        counts = loss.get(row["device_id"], {})
        received = int(counts.get("received") or 0)
        lost = int(counts.get("lost") or 0)
        nodes.append({
            "device_id": row["device_id"],
            "sensor_type": row["sensor_type"],
            "status": row["status"],
            "online": row["age_s"] < config.NODE_ONLINE_SECONDS,
            "age_s": row["age_s"],
            "last_reading_at": iso(row["ts"]),
            "calibration_valid": payload.get("calibration_valid"),
            "shift_id": row["shift_id"],
            "packets": {
                "window_hours": config.LOSS_WINDOW_HOURS,
                "received": received,
                "lost": lost,
                "loss_pct": round(100 * lost / (received + lost), 2) if received + lost else 0,
            },
            "last": payload,
        })
    return nodes


def list_readings(device, limit):
    where = "WHERE device_id = %s" if device else ""
    sql = f"""
      SELECT id, device_id, sensor_type, raw_json,
             COALESCE(timestamp_utc, created_at) AS ts,
             {STATUS_SQL} AS status
      FROM sensor_measurements {where}
      ORDER BY id DESC LIMIT %s
    """
    params = (device, limit) if device else (limit,)
    with connect() as conn, conn.cursor() as cur:
        cur.execute(sql, params)
        rows = cur.fetchall()
    return [
        {
            "id": row["id"],
            "device_id": row["device_id"],
            "sensor_type": row["sensor_type"],
            "ts": iso(row["ts"]),
            "status": row["status"],
            "data": json.loads(row["raw_json"]),
        }
        for row in rows
    ]


def list_events(device, limit):
    device_filter = "AND device_id = %s" if device else ""
    sql = f"""
      WITH com_status AS (
        SELECT id, device_id, sensor_type,
               COALESCE(timestamp_utc, created_at) AS ts,
               {STATUS_SQL} AS status
        FROM sensor_measurements
        WHERE created_at >= NOW() - INTERVAL %s DAY {device_filter}
      ), com_anterior AS (
        SELECT *, LAG(status) OVER (PARTITION BY device_id ORDER BY id) AS previous_status
        FROM com_status
      )
      SELECT id, device_id, sensor_type, ts, status, previous_status
      FROM com_anterior
      WHERE previous_status IS NOT NULL AND status <> previous_status
      ORDER BY id DESC LIMIT %s
    """
    params = (config.EVENTS_WINDOW_DAYS, device, limit) if device else (config.EVENTS_WINDOW_DAYS, limit)
    with connect() as conn, conn.cursor() as cur:
        cur.execute(sql, params)
        rows = cur.fetchall()
    return [{**row, "ts": iso(row["ts"])} for row in rows]
