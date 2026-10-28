# Subida para GitHub — V7

No Git Bash, dentro do repositório local:

```bash
cd /c/Users/Proprietario/Downloads/Projeto_ESP32
git status
git checkout -b feature/lora-mqtt-v7
```

Copie o conteúdo da pasta `Projeto_ESP32_LORA_RUIDO_VIBRACAO_V7_MQTT` para a raiz do repositório, preservando `arduino_ide`, `backend`, `docs`, `README.md` e `.gitignore`.

Depois:

```bash
git status
git add README.md .gitignore arduino_ide backend docs
git status
git commit -m "feat: integra LoRa, FFT de ruido e vibracao com gateway MQTT"
git push -u origin feature/lora-mqtt-v7
```

O arquivo `arduino_ide/Receptor_Gateway_LORA/secrets.h` está coberto pelo `.gitignore`. Publique somente `secrets.example.h`.

Antes do commit, confirme que `git status` NÃO mostra `secrets.h` nem `.env`.
