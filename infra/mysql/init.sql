-- Roda automaticamente na primeira subida do container.
-- Se alterar este arquivo depois, precisa de: docker compose down -v

CREATE TABLE IF NOT EXISTS node (
  id        VARCHAR(16) PRIMARY KEY,
  sampling  BOOLEAN     NOT NULL DEFAULT TRUE,
  last_seen DATETIME
);

CREATE TABLE IF NOT EXISTS reading (
  id       INT AUTO_INCREMENT PRIMARY KEY,
  node_id  VARCHAR(16) NOT NULL,
  ts       DATETIME    NOT NULL,
  peak_hz  FLOAT,                 -- bin de maior amplitude, atalho para a UI
  spectrum JSON        NOT NULL,  -- [{"hz":12.5,"amp":0.31}, ...] 33 bins
  INDEX idx_node_ts (node_id, ts)
);

INSERT INTO node (id, sampling) VALUES ('n1', TRUE)
  ON DUPLICATE KEY UPDATE id = id;
