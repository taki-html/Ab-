-- =============================================================================
-- Banco: eventos sonoros (ESP32 transmissor → receptor → armazenamento)
-- Idioma dos comentários: português
-- =============================================================================
-- OBSERVAÇÃO: se o seu MySQL for antigo (sem tipo JSON), troque a coluna
-- raw_json de "JSON" para "LONGTEXT" e mantenha o PHP gravando o texto JSON.
-- =============================================================================

CREATE DATABASE IF NOT EXISTS audio_industrial
  DEFAULT CHARACTER SET utf8mb4
  COLLATE utf8mb4_unicode_ci;

USE audio_industrial;

CREATE TABLE IF NOT EXISTS sound_events (
  -- ---------------------------------------------------------------------------
  -- id
  -- O que é: chave numérica automática do registro na tabela (cada linha).
  -- Necessário: sim (chave primária; o banco gera sozinho).
  -- ---------------------------------------------------------------------------
  id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,

  -- ---------------------------------------------------------------------------
  -- event_uuid
  -- O que é: identificador único global do evento, gerado no transmissor.
  -- Necessário: sim — evita gravar o mesmo evento duas vezes em retentativas.
  -- ---------------------------------------------------------------------------
  event_uuid VARCHAR(128) NOT NULL,

  -- ---------------------------------------------------------------------------
  -- device_id
  -- O que é: nome/código do transmissor (ex.: TX_MAQUINA_01), vem do firmware.
  -- Necessário: sim — para saber qual máquina/ponto gerou o evento.
  -- ---------------------------------------------------------------------------
  device_id VARCHAR(64) NOT NULL,

  -- ---------------------------------------------------------------------------
  -- tx_boot_id
  -- O que é: número da “sessão” do ESP32 transmissor após ligar/reiniciar.
  -- Necessário: sim para o firmware atual — o receptor reinicia a sequência
  -- quando o TX reinicia; ajuda a não rejeitar pacotes após reboot.
  -- ---------------------------------------------------------------------------
  tx_boot_id BIGINT UNSIGNED NOT NULL DEFAULT 0,

  -- ---------------------------------------------------------------------------
  -- event_seq
  -- O que é: contador crescente de eventos daquele transmissor (persistente).
  -- Necessário: sim — validação de ordem e detecção de falhas na rede.
  -- ---------------------------------------------------------------------------
  event_seq INT UNSIGNED NOT NULL,

  -- ---------------------------------------------------------------------------
  -- unix_start / unix_end
  -- O que é: instante de início e fim do evento em segundos desde 1970-01-01 (UTC).
  -- Necessário: sim — histórico e relatórios por data/hora (ajuste fuso no ESP/NTP).
  -- ---------------------------------------------------------------------------
  unix_start BIGINT NOT NULL,
  unix_end BIGINT NOT NULL,

  -- ---------------------------------------------------------------------------
  -- duration_ms
  -- O que é: duração total do evento em milissegundos (do início ao fim lógico).
  -- Necessário: sim — métrica principal de “quanto tempo fez barulho”.
  -- ---------------------------------------------------------------------------
  duration_ms INT UNSIGNED NOT NULL,

  -- ---------------------------------------------------------------------------
  -- adc_min, adc_max, adc_mean
  -- Compatibilidade histórica: os nomes adc_* foram mantidos para não quebrar
  -- integrações existentes. Na V3 com INMP441 eles armazenam RMS relativo I2S,
  -- que pode exceder 4095; por isso são BIGINT UNSIGNED.
  -- ---------------------------------------------------------------------------
  adc_min BIGINT UNSIGNED NOT NULL,
  adc_max BIGINT UNSIGNED NOT NULL,
  adc_mean BIGINT UNSIGNED NOT NULL,

  -- ---------------------------------------------------------------------------
  -- sample_count
  -- O que é: quantas amostras ADC foram usadas para calcular min/máx/média.
  -- Necessário: sim — transparência da estatística e diagnóstico de amostragem.
  -- ---------------------------------------------------------------------------
  sample_count INT UNSIGNED NOT NULL,

  -- ---------------------------------------------------------------------------
  -- est_db_mean
  -- O que é: estimativa de nível em dB (se você calibrou slope/offset no TX).
  -- Necessário: não — pode ficar NULL se não usar calibração para dB.
  -- ---------------------------------------------------------------------------
  est_db_mean DECIMAL(6,2) NULL,

  -- ---------------------------------------------------------------------------
  -- digital_support_hit
  -- O que é: 1 se o pino digital DO do KY-037 foi “alto” em algum momento no evento.
  -- Necessário: não para o cálculo principal — é apoio opcional ao limiar analógico.
  -- ---------------------------------------------------------------------------
  digital_support_hit TINYINT(1) NOT NULL DEFAULT 0,

  -- ---------------------------------------------------------------------------
  -- tx_rssi_dbm
  -- Compatibilidade histórica. Na V3 recebe o RSSI do enlace ESP-NOW medido no RX.
  -- ---------------------------------------------------------------------------
  tx_rssi_dbm SMALLINT NULL,

  -- Transporte e sensor usados no evento (V3: ESP-NOW + INMP441).
  sensor VARCHAR(32) NOT NULL DEFAULT 'INMP441',
  transport VARCHAR(24) NOT NULL DEFAULT 'ESP-NOW',
  radio_rssi_dbm SMALLINT NULL,

  -- ---------------------------------------------------------------------------
  -- rx_rssi_dbm
  -- O que é: força do Wi-Fi do próprio receptor quando processou o evento.
  -- Necessário: não — diagnóstico de rede local.
  -- ---------------------------------------------------------------------------
  rx_rssi_dbm SMALLINT NULL,

  -- ---------------------------------------------------------------------------
  -- rx_unix
  -- O que é: instante em que o receptor recebeu/encaminhou (segundos Unix).
  -- Necessário: não — útil para auditar atraso entre TX e gravação no servidor.
  -- ---------------------------------------------------------------------------
  rx_unix BIGINT NULL,

  -- ---------------------------------------------------------------------------
  -- integrity_crc32
  -- O que é: checksum dos campos principais acordados entre TX e RX (integridade).
  -- Necessário: sim no fluxo atual — detecta JSON corrompido ou adulterado.
  -- ---------------------------------------------------------------------------
  integrity_crc32 BIGINT UNSIGNED NOT NULL,

  -- ---------------------------------------------------------------------------
  -- raw_json
  -- O que é: cópia integral do JSON recebido (auditoria, novos campos no futuro).
  -- Necessário: recomendado — se quiser economizar espaço, pode remover e ajustar o PHP.
  -- ---------------------------------------------------------------------------
  raw_json JSON NOT NULL,

  -- ---------------------------------------------------------------------------
  -- created_at
  -- O que é: data/hora em que a linha foi inserida no MySQL (horário do servidor).
  -- Necessário: sim — padrão automático; bom para ordem de ingestão.
  -- ---------------------------------------------------------------------------
  created_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,

  PRIMARY KEY (id),
  UNIQUE KEY uq_event_uuid (event_uuid),
  KEY idx_device_time (device_id, unix_start),
  KEY idx_created (created_at)
) ENGINE=InnoDB;

-- =============================================================================
-- Cadastro de máquinas / pontos de medição — padrão de “média segura” (RMS)
-- =============================================================================
-- Use esta tabela para alterar RAPIDAMENTE, no MySQL (phpMyAdmin, DBeaver, etc.),
-- o limite de referência por equipamento. O device_id deve ser IGUAL ao
-- DEVICE_ID configurado no firmware do transmissor (ex.: TX_MAQUINA_01).
-- Na V3 os campos adc_* mantêm o nome por compatibilidade, mas a unidade é RMS relativo do INMP441.
-- =============================================================================

CREATE TABLE IF NOT EXISTS maquinas (
  -- Chave interna (automática).
  id INT UNSIGNED NOT NULL AUTO_INCREMENT,

  -- Código do transmissor (único) — amarra ao campo device_id dos eventos.
  device_id VARCHAR(64) NOT NULL,

  -- Nome amigável para relatório / painel (ex.: “Prensa hidráulica linha 2”).
  nome VARCHAR(128) NOT NULL,

  -- RMS médio de referência “normal” da máquina em operação estável (padrão alvo).
  -- Opcional: pode ser NULL se você só usar teto/piso.
  adc_media_referencia BIGINT UNSIGNED NULL,

  -- Teto: se adc_mean do evento for MAIOR que este valor → fora do padrão seguro.
  adc_media_max_segura BIGINT UNSIGNED NOT NULL DEFAULT 2500,

  -- Piso opcional: se preenchido e adc_mean for MENOR → abaixo do esperado (anomalia).
  adc_media_min_segura BIGINT UNSIGNED NULL,

  -- 1 = usar este cadastro nas consultas da view; 0 = ignorar (máquina desativada).
  ativo TINYINT(1) NOT NULL DEFAULT 1,

  -- Observações livres (calibração, data da última inspeção sonora, etc.).
  notas TEXT NULL,

  atualizado_em TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,

  PRIMARY KEY (id),
  UNIQUE KEY uq_maquinas_device (device_id),
  KEY idx_maquinas_ativo (ativo)
) ENGINE=InnoDB;

-- Exemplo (ajuste ou apague): descomente e rode após criar as tabelas.
-- INSERT INTO maquinas (device_id, nome, adc_media_referencia, adc_media_max_segura, adc_media_min_segura, ativo)
-- VALUES ('TX_MAQUINA_01', 'Máquina exemplo', 1400, 2600, 800, 1);

-- =============================================================================
-- View: eventos + cadastro da máquina + status em relação ao padrão
-- =============================================================================
-- Consulte esta view em dashboards ou exportações em vez de só sound_events,
-- quando quiser ver se o evento ficou “dentro do limite” que você definiu.
-- =============================================================================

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
  e.sensor,
  e.transport,
  e.radio_rssi_dbm,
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
