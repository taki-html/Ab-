-- Migração NoiseGuard V3 — INMP441 + ESP-NOW
-- Execute uma vez em bancos criados com o schema antigo KY-037/SMALLINT.

USE audio_industrial;

ALTER TABLE sound_events
  MODIFY COLUMN adc_min BIGINT UNSIGNED NOT NULL,
  MODIFY COLUMN adc_max BIGINT UNSIGNED NOT NULL,
  MODIFY COLUMN adc_mean BIGINT UNSIGNED NOT NULL,
  ADD COLUMN sensor VARCHAR(32) NOT NULL DEFAULT 'INMP441' AFTER tx_rssi_dbm,
  ADD COLUMN transport VARCHAR(24) NOT NULL DEFAULT 'ESP-NOW' AFTER sensor,
  ADD COLUMN radio_rssi_dbm SMALLINT NULL AFTER transport;

ALTER TABLE maquinas
  MODIFY COLUMN adc_media_referencia BIGINT UNSIGNED NULL,
  MODIFY COLUMN adc_media_max_segura BIGINT UNSIGNED NOT NULL DEFAULT 2500,
  MODIFY COLUMN adc_media_min_segura BIGINT UNSIGNED NULL;
