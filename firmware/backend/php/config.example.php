<?php
/**
 * Copie para config.php e ajuste credenciais (não versionar em produção).
 */
return [
    'db_host' => '127.0.0.1',
    'db_port' => 3306,
    'db_name' => 'audio_industrial',
    'db_user' => 'usuario_mysql',
    'db_pass' => 'senha_segura',
    /** Mesmo valor que PHP_API_TOKEN no secrets.h do ESP32 receptor */
    'api_token' => 'troque_este_token_longo_e_secreto',
];
