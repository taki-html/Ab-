-- Migração para quem já tinha só sound_events: executa tabela maquinas + view.
USE audio_industrial;

CREATE TABLE IF NOT EXISTS maquinas (
  id INT UNSIGNED NOT NULL AUTO_INCREMENT,
  device_id VARCHAR(64) NOT NULL,
  nome VARCHAR(128) NOT NULL,
  adc_media_referencia SMALLINT UNSIGNED NULL,
  adc_media_max_segura SMALLINT UNSIGNED NOT NULL DEFAULT 2500,
  adc_media_min_segura SMALLINT UNSIGNED NULL,
  ativo TINYINT(1) NOT NULL DEFAULT 1,
  notas TEXT NULL,
  atualizado_em TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
  PRIMARY KEY (id),
  UNIQUE KEY uq_maquinas_device (device_id),
  KEY idx_maquinas_ativo (ativo)
) ENGINE=InnoDB;

CREATE OR REPLACE VIEW v_eventos_com_padrao AS
SELECT
  e.id,
  e.event_uuid,
  e.device_id,
  e.event_seq,
  e.unix_start,
  e.unix_end,
  e.duration_ms,
  e.adc_min,
  e.adc_max,
  e.adc_mean,
  e.sample_count,
  e.est_db_mean,
  e.created_at,
  m.nome AS nome_maquina,
  m.adc_media_referencia,
  m.adc_media_max_segura,
  m.adc_media_min_segura,
  CASE
    WHEN m.id IS NULL OR m.ativo = 0 THEN 'sem_cadastro_ou_inativo'
    WHEN e.adc_mean > m.adc_media_max_segura THEN 'acima_da_media_segura'
    WHEN m.adc_media_min_segura IS NOT NULL AND e.adc_mean < m.adc_media_min_segura
      THEN 'abaixo_da_media_segura'
    ELSE 'dentro_do_padrao'
  END AS conformidade_com_padrao
FROM sound_events e
LEFT JOIN maquinas m ON m.device_id = e.device_id AND m.ativo = 1;
