# Ruído ocupacional — calibração e NR-15

## O que o firmware mede

O nó INMP441 calcula continuamente:

- FFT de 2048 pontos a 32 kHz (15,625 Hz/bin);
- ponderação A aplicada no domínio da frequência;
- dB(A) instantâneo estimado;
- resposta SLOW aproximada por média exponencial de energia com constante de 1 s;
- LAeq da jornada (`shift_id`) atual, com troca automática comandada pelo gateway;
- dose acumulada baseada na tabela do Anexo 1 da NR-15;
- frequência dominante e oito bandas espectrais.

**Não é feita subtração de ruído de fundo no valor de segurança.** Para avaliação ocupacional, remover energia acústica poderia subestimar a exposição do trabalhador.

## Calibração

O firmware possui uma referência provisória de datasheet do INMP441. Ela não substitui calibração real.

Procedimento recomendado para o protótipo:

1. Posicione um sonômetro de referência e o INMP441 o mais próximos possível.
2. Use ponderação A e resposta SLOW no instrumento de referência.
3. Aplique dois níveis estáveis e digite no Monitor Serial:

```text
CAL P1 70.0
CAL P2 90.0
CAL SAVE
CAL SHOW
```

Cada ponto usa aproximadamente 2 s de média energética para ficar mais estável. Os coeficientes ficam gravados em `Preferences`/NVS.

**Enquanto `CAL SAVE` não gerar uma calibração válida, o firmware publica `calibration_valid=false` e `safety_valid=false`; dose/limite/EPI não devem ser interpretados como decisão de segurança.**

## Jornada

Na V8.1 o gateway define automaticamente a jornada pelo NTP e envia o `shift_id` no ACK LoRa. O nó só reinicia LAeq/dose quando o identificador muda. `SHIFT RESET` continua disponível apenas para reset manual de manutenção.

## NR-15 Anexo 1

O firmware implementa a tabela brasileira de ruído contínuo/intermitente: 85 dB(A)=8 h, 90 dB(A)=4 h, 95 dB(A)=2 h, 100 dB(A)=1 h e os demais pontos oficiais da tabela. Para valores intermediários, usa o próximo nível mais alto da tabela.

Acima de 115 dB(A), o firmware gera estado crítico quando não existe proteção cadastrada.

## Protetor auditivo

Em `Config.h`, preencha o valor **NRRsf do protetor real**:

```cpp
static constexpr float PROTECTOR_NRR_SF_DB = 0.0f;
```

O firmware informa:

- NRRsf mínimo indicativo para levar o nível estimado a 85 dB(A);
- nível protegido estimado = nível ambiente - NRRsf;
- `EPI_OK`, `EPI_INSUFICIENTE` ou `SELECIONAR_EPI`.

Esse cálculo é **orientativo**. A seleção legal do EPI exige CA válido, análise de SST e método aplicável. O protótipo não substitui dosímetro/sonômetro certificado nem laudo profissional.

## Local da medição

A NR-15 determina medição próxima ao ouvido do trabalhador para caracterização da exposição. Um sensor fixo na fábrica funciona muito bem como monitor de área/alerta, mas não é automaticamente equivalente a uma dosimetria pessoal.

## Referências técnicas usadas nesta versão

- Ministério do Trabalho e Emprego — NR-15, Anexo 1, Limites de tolerância para ruído contínuo ou intermitente.
- Ministério do Trabalho e Emprego — NR-6, proteção auditiva.
- Fundacentro — Parecer nº 1/2022/SLEP/DPA, discussão do NRRsf e ABNT NBR 16077/2021.
- TDK/InvenSense — datasheet do INMP441 (sensibilidade típica -26 dBFS a 1 kHz / 94 dB SPL).


## Persistência da jornada

A V8.1 salva em `Preferences` um checkpoint de LAeq/dose a cada 5 minutos. Em reboot dentro do mesmo `shift_id`, o estado é restaurado. Se o gateway informar um turno diferente, o estado anterior é descartado e uma nova jornada começa. Isso melhora a continuidade do protótipo, mas não transforma o conjunto em dosímetro legal certificado.
