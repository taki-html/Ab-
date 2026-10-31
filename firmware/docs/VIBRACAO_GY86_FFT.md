# Vibração — GY-86 / MPU6050 / FFT

O nó de vibração usa o MPU6050 do GY-86 como acelerômetro triaxial. Não existe conversão para dB.

## Aquisição

- `Fs = 1000 Hz`
- `N = 1024`
- resolução: `1000/1024 = 0,9765625 Hz/bin`
- faixa de análise do projeto: `5 a 180 Hz`
- velocidade/deslocamento espectral: a partir de `10 Hz`

A média de cada eixo é removida antes da FFT para reduzir componente DC/gravitacional. É aplicada janela Hann e a potência unilateral é corrigida pelo ganho de potência da janela; a faixa analisada não é artificialmente escalada para o RMS total.

## Grandezas

A aceleração medida é convertida para `g` e `m/s²`.

Para cada componente espectral de frequência `f`:

```text
omega = 2*pi*f
V(f) = A(f)/omega
X(f) = A(f)/(omega^2)
```

A energia integrada fornece estimativas de:

- velocidade RMS em `mm/s`;
- deslocamento RMS em `µm`.

O corte inferior de 10 Hz reduz a amplificação da deriva causada por `1/f` e `1/f²`.

## FFT e condição

São enviados:
- pico dominante em Hz;
- segundo e terceiro picos em Hz;
- distribuição por bandas;
- RPM estimado pelo pico dominante;
- fator de crista;
- baseline da máquina saudável.

O baseline considera velocidade, deslocamento, frequência dominante e forma do espectro. A classificação final é `SEM_BASELINE`, `NORMAL`, `ATENCAO` ou `ANOMALIA`.

## Limitação

Velocidade, deslocamento e RPM são estimativas de protótipo. O pico dominante pode ser um harmônico, e o MPU6050 não substitui instrumentação industrial calibrada. Para uso normativo, validar o conjunto contra instrumento de referência e limites do fabricante/norma aplicável.


## GY-86 / ambiente

O firmware não presume um único barômetro. Ele tenta identificar MS5611 ou BMP180/BMP085 nos endereços 0x77/0x76. Temperatura e pressão são dados auxiliares; se o barômetro não for reconhecido, `environment_valid=false` e a análise de vibração continua normalmente.
