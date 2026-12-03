"""Nó falso: faz o papel dos dois nós e do gateway, publicando o JSON do §5 da arquitetura.

Não roda FFT: a FFT é validada no hardware, com tom conhecido. Ao sair com Ctrl+C a conexão
cai sem DISCONNECT, como um gateway sem energia, e o broker publica o Last Will.

    docker compose exec backend python tools/fake-node.py
    docker compose exec backend python tools/fake-node.py --sem-calibracao
    docker compose exec backend python tools/fake-node.py --perda 0.1 --duplicar
"""
import argparse
import json
import math
import os
import random
import secrets
import time
from datetime import datetime, timedelta, timezone

import paho.mqtt.client as mqtt

STATUS_TOPIC = "fabrica/gateway/01/status"
NOISE_TOPIC = "fabrica/area/01/ruido"
VIBRATION_TOPIC = "fabrica/maquina/01/vibracao"
NOISE_BANDS = ["31_125", "125_250", "250_500", "500_1000", "1000_2000", "2000_4000", "4000_8000", "8000_15000"]
VIBRATION_BANDS = ["5_10", "10_25", "25_50", "50_100", "100_150", "150_180"]


def shift_id(now):
    """Mesma conta do gateway: AAAAMMDDT em UTC-3, turnos às 6, 14 e 22 h."""
    local = now - timedelta(hours=3)
    if local.hour >= 22:
        turn = 3
    elif local.hour >= 14:
        turn = 2
    elif local.hour >= 6:
        turn = 1
    else:
        turn, local = 3, local - timedelta(days=1)
    return int(local.strftime("%Y%m%d")) * 10 + turn


def bands(names, prefix, center):
    weights = [math.exp(-((i - center) ** 2)) + random.uniform(0.02, 0.08) for i in range(len(names))]
    total = sum(weights)
    return {f"{prefix}_{name}_pct": round(100 * w / total, 2) for name, w in zip(names, weights)}


def common(sensor_type, device_id, node_id, boot_id, seq, now):
    return {
        "schema_version": 9, "sensor_type": sensor_type, "device_id": device_id,
        "gateway_id": "GATEWAY_01", "node_id": node_id, "boot_id": boot_id, "seq": seq,
        "timestamp_unix": int(now.timestamp()), "timestamp_valid": True,
        "timestamp_utc": now.strftime("%Y-%m-%dT%H:%M:%SZ"),
        "transport": "LORA_SX1276", "packet_crc_valid": True,
        "radio_rssi_dbm": random.randint(-82, -66), "radio_snr_db": round(random.uniform(5, 10), 1),
    }


def noise_reading(step, seq, boot_id, dose, calibrated, now):
    spl = 80 + 8 * math.sin(step / 6) + random.uniform(-0.8, 0.8)
    tone = 437.5 if (step // 6) % 2 == 0 else 875.0  # o teste de 440 Hz e 880 Hz
    reading = common("NOISE", "RUIDO_FABRICA_01", 1, boot_id, seq, now)
    reading.update({
        "area_id": 1, "shift_id": shift_id(now),
        "spl_dba_slow": round(spl, 1), "laeq_dba": round(spl - 1.5, 1), "max_dba": round(spl + 7, 1),
        "dominant_frequency_hz": tone,
        "calibration_valid": calibrated, "safety_valid": calibrated,
        "calibration_source": "USER" if calibrated else "DATASHEET_APPROX",
        "fft_sample_rate_hz": 32000, "fft_size": 2048, "fft_resolution_hz": 15.625,
        **bands(NOISE_BANDS, "noise_band", 2 if tone < 500 else 3),
    })
    if calibrated:
        above_85 = spl >= 85
        reading.update({
            "exposure_status": "ATENCAO" if above_85 or dose >= 50 else "OK",
            "protector_status": "SELECIONAR_EPI" if above_85 else "SEM_INDICACAO_85",
            "nr15_dose_pct": round(dose, 2),
            "max_exposure_minutes": 480 if above_85 else None,
            "remaining_minutes": round(480 * (1 - dose / 100)) if above_85 else None,
            "required_attenuation_db": round(max(spl - 85, 0), 1),
            "protector_nrrsf_db": 0.0, "estimated_protected_dba": round(spl, 1),
        })
    else:
        reading.update({
            "exposure_status": "NAO_CALIBRADO", "protector_status": "NAO_CALIBRADO",
            "nr15_dose_pct": None, "max_exposure_minutes": None, "remaining_minutes": None,
            "required_attenuation_db": None, "protector_nrrsf_db": 0.0, "estimated_protected_dba": None,
        })
    return reading


def vibration_reading(step, seq, boot_id, now):
    phase = step % 24  # a cada 2 min, uma excursão: NORMAL, ATENCAO, ANOMALIA, ATENCAO, NORMAL
    status, factor = "NORMAL", 1.0
    if phase in (18, 19, 22, 23):
        status, factor = "ATENCAO", 1.6
    elif phase in (20, 21):
        status, factor = "ANOMALIA", 2.4
    velocity = 1.8 * factor + random.uniform(-0.1, 0.1)
    rms = [round(v * factor + random.uniform(-0.001, 0.001), 4) for v in (0.012, 0.010, 0.031)]
    vector = round(math.sqrt(sum(v * v for v in rms)), 4)
    peak = round(vector * 3 + random.uniform(0, 0.01), 4)
    dominant = round(29.3 + random.uniform(-0.2, 0.2), 2)
    reading = common("VIBRATION", "VIBRACAO_MAQUINA_01", 2, boot_id, seq, now)
    reading.update({
        "machine_id": 1,
        "rms_x_g": rms[0], "rms_y_g": rms[1], "rms_z_g": rms[2],
        "rms_vector_g": vector, "rms_vector_m_s2": round(vector * 9.80665, 4), "peak_g": peak,
        "velocity_rms_mm_s_est": round(velocity, 2), "displacement_rms_um_est": round(velocity * 5.2, 2),
        "dominant_frequency_hz": dominant, "peak_2_frequency_hz": round(dominant * 2, 2), "peak_3_frequency_hz": 0.0,
        "dominant_rpm_est": round(dominant * 60), "crest_factor": round(peak / vector, 2), "dominant_axis": "Z",
        "condition_status": status,
        "environment_valid": True, "ambient_temperature_c": 24.85, "pressure_hpa": 1012.4,
        "fft_sample_rate_hz": 1000, "fft_size": 1024, "fft_resolution_hz": 0.9765625,
        **bands(VIBRATION_BANDS, "vib_band", 2),
    })
    return reading


def main():
    parser = argparse.ArgumentParser(description="Publica leituras falsas no formato do firmware V8.1.")
    parser.add_argument("--broker", default=os.getenv("MQTT_HOST", "mosquitto"))
    parser.add_argument("--intervalo", type=float, default=5, help="segundos entre pacotes")
    parser.add_argument("--pacotes", type=int, default=0, help="para depois de N rodadas (0 = sem fim)")
    parser.add_argument("--sem-calibracao", action="store_true", help="nó de ruído como sai de fábrica")
    parser.add_argument("--perda", type=float, default=0, help="fração de pacotes perdidos no rádio (0 a 1)")
    parser.add_argument("--duplicar", action="store_true", help="publica cada leitura duas vezes")
    args = parser.parse_args()

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="fake-gateway")
    if os.getenv("MQTT_USER"):  # no servidor online o broker exige senha
        client.username_pw_set(os.getenv("MQTT_USER"), os.getenv("MQTT_PASS", ""))
    client.will_set(STATUS_TOPIC, '{"gateway_id":"GATEWAY_01","online":false}', qos=1, retain=True)
    client.connect(args.broker, 1883, keepalive=30)
    client.loop_start()
    print(f"[NÓ FALSO] conectado em {args.broker}:1883 (Ctrl+C simula queda do gateway)")

    noise_boot, vibration_boot = secrets.token_hex(8).upper(), secrets.token_hex(8).upper()
    counters = {"noise_packets": 0, "vibration_packets": 0}
    dose = 0.0
    last_status = -30.0

    def publish(topic, reading, counter):
        if random.random() < args.perda:
            print(f"[NÓ FALSO] perdido no rádio: {reading['device_id']} seq={reading['seq']}")
            return
        counters[counter] += 1
        for _ in range(2 if args.duplicar else 1):
            client.publish(topic, json.dumps(reading), qos=1).wait_for_publish()
        print(f"[NÓ FALSO] {topic} seq={reading['seq']}")

    step = 0
    while args.pacotes == 0 or step < args.pacotes:
        now = datetime.now(timezone.utc)
        if time.monotonic() - last_status >= 30:
            last_status = time.monotonic()
            status = {
                "gateway_id": "GATEWAY_01", "online": True, "ip": "192.168.137.119",
                "timestamp_unix": int(now.timestamp()), "timestamp_valid": True, **counters,
                "crc_errors": 0, "queue_drops": 0, "firmware": "8.1.0", "shift_id": shift_id(now),
            }
            client.publish(STATUS_TOPIC, json.dumps(status), qos=1, retain=True).wait_for_publish()
        step += 1
        dose = min(dose + 0.4, 120)
        publish(NOISE_TOPIC, noise_reading(step, step, noise_boot, dose, not args.sem_calibracao, now), "noise_packets")
        publish(VIBRATION_TOPIC, vibration_reading(step, step, vibration_boot, now), "vibration_packets")
        time.sleep(args.intervalo + random.uniform(0, 0.7))


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
