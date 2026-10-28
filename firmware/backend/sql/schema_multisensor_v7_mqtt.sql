CREATE DATABASE IF NOT EXISTS audio_industrial DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
USE audio_industrial;

CREATE TABLE IF NOT EXISTS sensor_measurements (
  id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
  sensor_type VARCHAR(24) NOT NULL,
  device_id VARCHAR(64) NOT NULL,
  gateway_id VARCHAR(64) NULL,
  node_id SMALLINT UNSIGNED NOT NULL,
  area_id SMALLINT UNSIGNED NULL,
  machine_id SMALLINT UNSIGNED NULL,
  seq BIGINT UNSIGNED NOT NULL,
  timestamp_unix BIGINT UNSIGNED NULL,
  timestamp_utc DATETIME NULL,

  -- Ruido ocupacional
  spl_dba_slow DECIMAL(7,2) NULL,
  laeq_dba DECIMAL(7,2) NULL,
  max_dba DECIMAL(7,2) NULL,
  nr15_dose_pct DECIMAL(10,3) NULL,
  max_exposure_minutes INT UNSIGNED NULL,
  remaining_minutes INT UNSIGNED NULL,
  required_attenuation_db DECIMAL(7,2) NULL,
  protector_nrrsf_db DECIMAL(7,2) NULL,
  estimated_protected_dba DECIMAL(7,2) NULL,
  exposure_status VARCHAR(32) NULL,
  protector_status VARCHAR(40) NULL,
  calibration_source VARCHAR(32) NULL,

  -- Vibracao / condicao da maquina
  rms_x_g DECIMAL(12,6) NULL,
  rms_y_g DECIMAL(12,6) NULL,
  rms_z_g DECIMAL(12,6) NULL,
  rms_vector_g DECIMAL(12,6) NULL,
  rms_vector_m_s2 DECIMAL(12,6) NULL,
  peak_g DECIMAL(12,6) NULL,
  velocity_rms_mm_s_est DECIMAL(12,4) NULL,
  displacement_rms_um_est DECIMAL(14,4) NULL,
  dominant_frequency_hz DECIMAL(12,3) NULL,
  peak_2_frequency_hz DECIMAL(12,3) NULL,
  peak_3_frequency_hz DECIMAL(12,3) NULL,
  dominant_rpm_est DECIMAL(12,2) NULL,
  crest_factor DECIMAL(10,4) NULL,
  dominant_axis CHAR(1) NULL,
  condition_status VARCHAR(24) NULL,
  ambient_temperature_c DECIMAL(8,2) NULL,
  pressure_hpa DECIMAL(10,2) NULL,

  radio_rssi_dbm SMALLINT NULL,
  radio_snr_db DECIMAL(7,2) NULL,
  transport VARCHAR(24) NOT NULL DEFAULT 'LORA_SX1276',
  mqtt_topic VARCHAR(160) NULL,
  raw_json JSON NOT NULL,
  created_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,

  PRIMARY KEY(id),
  UNIQUE KEY uq_node_seq(node_id,seq),
  KEY idx_machine_created(machine_id,created_at),
  KEY idx_area_created(area_id,created_at),
  KEY idx_device_created(device_id,created_at),
  KEY idx_type_created(sensor_type,created_at)
) ENGINE=InnoDB;
