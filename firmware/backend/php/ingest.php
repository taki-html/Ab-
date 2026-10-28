<?php
/**
 * Recebe POST JSON do ESP32 receptor, valida o token e grava em MySQL.
 * Resposta em JSON para o receptor confirmar ao transmissor (ACK da cadeia).
 * (Descrição das colunas da tabela: ver backend/sql/schema.sql em português.)
 */
declare(strict_types=1);

header('Content-Type: application/json; charset=utf-8');

function fail(int $http, string $code, string $msg): void {
    http_response_code($http);
    echo json_encode(['ok' => false, 'erro' => $code, 'mensagem' => $msg], JSON_UNESCAPED_UNICODE);
    exit;
}

if ($_SERVER['REQUEST_METHOD'] !== 'POST') {
    fail(405, 'metodo', 'Utilize o método POST');
}

$cfgPath = __DIR__ . '/config.php';
if (!is_readable($cfgPath)) {
    fail(500, 'config', 'Arquivo config.php ausente — copie config.example.php para config.php');
}
$cfg = require $cfgPath;

$apiToken = trim((string) ($cfg['api_token'] ?? ''));
if ($apiToken === '') {
    fail(500, 'config', 'Defina api_token em config.php (não pode ficar vazio)');
}

$token = $_SERVER['HTTP_X_API_TOKEN'] ?? '';
if ($token === '' || !hash_equals($apiToken, $token)) {
    fail(401, 'auth', 'Token de API inválido ou em falta (cabeçalho X-Api-Token)');
}

/** Alinhado ao limite do receptor ESP32 (MAX_BODY_BYTES + margem). */
$maxBody = 8192;
$raw = file_get_contents('php://input', false, null, 0, $maxBody + 1) ?: '';
if ($raw === '') {
    fail(400, 'corpo', 'Corpo da requisição vazio');
}
if (strlen($raw) > $maxBody) {
    fail(413, 'corpo', 'Corpo excede ' . $maxBody . ' bytes');
}

$data = json_decode($raw, true);
if (!is_array($data)) {
    fail(400, 'json', 'JSON inválido no corpo');
}

$required = ['event_uuid', 'device_id', 'event_seq', 'unix_start', 'unix_end', 'duration_ms',
    'adc_min', 'adc_max', 'adc_mean', 'sample_count', 'integrity_crc32'];
foreach ($required as $k) {
    if (!array_key_exists($k, $data)) {
        fail(422, 'campo', 'Campo obrigatório em falta: ' . $k);
    }
}

$dbPort = isset($cfg['db_port']) ? (int) $cfg['db_port'] : 3306;
$dsn = sprintf('mysql:host=%s;port=%d;dbname=%s;charset=utf8mb4', $cfg['db_host'], $dbPort, $cfg['db_name']);
try {
    $pdo = new PDO($dsn, $cfg['db_user'], $cfg['db_pass'], [
        PDO::ATTR_ERRMODE => PDO::ERRMODE_EXCEPTION,
    ]);
} catch (Throwable $e) {
    fail(500, 'bd', 'Falha ao ligar à base de dados MySQL');
}

$uuid = (string) $data['event_uuid'];
if (strlen($uuid) < 8 || strlen($uuid) > 128) {
    fail(422, 'campo', 'event_uuid com tamanho inválido');
}

$sql = <<<SQL
INSERT INTO sound_events (
  event_uuid, device_id, tx_boot_id, event_seq, unix_start, unix_end, duration_ms,
  adc_min, adc_max, adc_mean, sample_count, est_db_mean, digital_support_hit,
  tx_rssi_dbm, sensor, transport, radio_rssi_dbm, rx_rssi_dbm, rx_unix, integrity_crc32, raw_json
) VALUES (
  :event_uuid, :device_id, :tx_boot_id, :event_seq, :unix_start, :unix_end, :duration_ms,
  :adc_min, :adc_max, :adc_mean, :sample_count, :est_db_mean, :digital_support_hit,
  :tx_rssi_dbm, :sensor, :transport, :radio_rssi_dbm, :rx_rssi_dbm, :rx_unix, :integrity_crc32, :raw_json
)
SQL;

$estDb = $data['est_db_mean_calibrated'] ?? null;

$stmt = $pdo->prepare($sql);
try {
    $stmt->execute([
        ':event_uuid' => $uuid,
        ':device_id' => (string) $data['device_id'],
        ':tx_boot_id' => (int) ($data['tx_boot_id'] ?? 0),
        ':event_seq' => (int) $data['event_seq'],
        ':unix_start' => (int) $data['unix_start'],
        ':unix_end' => (int) $data['unix_end'],
        ':duration_ms' => (int) $data['duration_ms'],
        ':adc_min' => (int) $data['adc_min'],
        ':adc_max' => (int) $data['adc_max'],
        ':adc_mean' => (int) $data['adc_mean'],
        ':sample_count' => (int) $data['sample_count'],
        ':est_db_mean' => $estDb !== null ? (float) $estDb : null,
        ':digital_support_hit' => !empty($data['digital_support_hit']) ? 1 : 0,
        ':tx_rssi_dbm' => isset($data['tx_rssi_dbm']) ? (int) $data['tx_rssi_dbm'] : null,
        ':sensor' => substr((string) ($data['sensor'] ?? 'INMP441'), 0, 32),
        ':transport' => substr((string) ($data['transport'] ?? 'ESP-NOW'), 0, 24),
        ':radio_rssi_dbm' => isset($data['radio_rssi_dbm']) ? (int) $data['radio_rssi_dbm'] : null,
        ':rx_rssi_dbm' => isset($data['rx_rssi_dbm']) ? (int) $data['rx_rssi_dbm'] : null,
        ':rx_unix' => isset($data['rx_unix']) ? (int) $data['rx_unix'] : null,
        ':integrity_crc32' => (int) $data['integrity_crc32'],
        ':raw_json' => $raw,
    ]);
} catch (PDOException $e) {
    if ((int) $e->errorInfo[1] === 1062) {
        echo json_encode([
            'ok' => true,
            'duplicate' => true,
            'message' => 'UUID já existente',
        ], JSON_UNESCAPED_UNICODE);
        exit;
    }
    fail(500, 'bd_inserir', 'Erro ao inserir o registro na tabela');
}

echo json_encode([
    'ok' => true,
    'id' => (int) $pdo->lastInsertId(),
    'event_uuid' => $uuid,
    'mensagem' => 'Registro gravado com sucesso',
], JSON_UNESCAPED_UNICODE);
