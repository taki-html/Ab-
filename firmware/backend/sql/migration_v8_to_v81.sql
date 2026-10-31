-- Migracao V8 -> V8.1 / schema 9
-- Execute em uma base V8 existente antes de iniciar o subscriber V8.1.
USE audio_industrial;

ALTER TABLE sensor_measurements
  ADD COLUMN boot_id CHAR(16) NULL AFTER node_id,
  ADD COLUMN shift_id BIGINT UNSIGNED NULL AFTER seq;

-- A chave antiga pode confundir uma nova inicializacao que recomecou seq.
ALTER TABLE sensor_measurements DROP INDEX uq_node_seq;

-- Linhas historicas V8 nao possuem boot_id. Mantemos NULL apenas para preservar o historico.
-- Novos dados V8.1 sempre trazem boot_id preenchido pelo backend.
ALTER TABLE sensor_measurements
  ADD UNIQUE KEY uq_device_boot_seq(device_id,boot_id,seq),
  ADD KEY idx_shift_created(shift_id,created_at);
