# Subida para GitHub — V8.1

Partindo da branch V7 já publicada, crie uma branch de revisão:

```bash
cd /c/Users/Proprietario/Downloads/Projeto_ESP32
git status
git switch feature/lora-mqtt-v7
git switch -c feature/lora-mqtt-v8
```

Copie o conteúdo do ZIP V8 para a raiz de `Projeto_ESP32`, mesclando `arduino_ide`, `backend`, `docs`, `README.md` e `.gitignore`.

Depois:

```bash
git add -A
git status
git commit -m "fix: revisa LoRa, FFT, MQTT QoS1 e validacao multisensor"
git push -u origin feature/lora-mqtt-v8
```

`secrets.h`, `.env`, `__pycache__` e `*.pyc` estão no `.gitignore`. Antes do commit, confirme que não aparecem em `git status`.
