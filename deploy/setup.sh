#!/usr/bin/env bash
# Prepara uma VM Ubuntu (AWS, Oracle ou outra) e sobe broker + banco + backend.
# Rodar de dentro do repositório clonado:  bash deploy/setup.sh
# Pode rodar de novo sem problema (ex.: depois de um git pull).
set -euo pipefail
cd "$(dirname "$0")/.."

echo "== 1/6 Docker"
if ! command -v docker >/dev/null; then
  curl -fsSL https://get.docker.com | sudo sh
fi

echo "== 2/6 Swap de 2 GB (a VM grátis menor tem só 1 GB de RAM)"
if [ ! -f /swapfile ]; then
  sudo fallocate -l 2G /swapfile
  sudo chmod 600 /swapfile
  sudo mkswap /swapfile
  sudo swapon /swapfile
  echo '/swapfile none swap sw 0 0' | sudo tee -a /etc/fstab >/dev/null
fi

echo "== 3/6 Firewall da VM: libera 1883 (MQTT) e 8000 (dashboard)"
# Na AWS quem filtra é o security group e isto não muda nada; na imagem da Oracle o iptables da VM bloqueia tudo menos SSH.
for port in 1883 8000; do
  sudo iptables -C INPUT -p tcp --dport "$port" -j ACCEPT 2>/dev/null \
    || sudo iptables -I INPUT 1 -p tcp --dport "$port" -j ACCEPT
  # Mesma regra no arquivo que o Ubuntu carrega no boot, antes da linha de REJECT.
  rule="-A INPUT -p tcp -m tcp --dport $port -j ACCEPT"
  if [ -f /etc/iptables/rules.v4 ] && ! sudo grep -qF -- "$rule" /etc/iptables/rules.v4; then
    sudo sed -i "/^-A INPUT -j REJECT/i $rule" /etc/iptables/rules.v4
  fi
done

echo "== 4/6 Senhas (geradas uma vez e guardadas no .env)"
if [ ! -f .env ]; then
  cat > .env <<EOF
COMPOSE_FILE=docker-compose.yml:docker-compose.prod.yml
MYSQL_ROOT_PASSWORD=$(openssl rand -hex 12)
MQTT_BACKEND_PASS=$(openssl rand -hex 12)
MQTT_GATEWAY_PASS=$(openssl rand -hex 12)
EOF
  chmod 600 .env
fi
set -a; . ./.env; set +a

echo "== 5/6 Usuários do Mosquitto: gateway e backend"
sudo rm -f infra/mosquitto/config/passwd
sudo docker run --rm -v "$PWD/infra/mosquitto/config:/m" eclipse-mosquitto:2 sh -c \
  'mosquitto_passwd -c -b /m/passwd gateway "$1" && mosquitto_passwd -b /m/passwd backend "$2"' \
  _ "$MQTT_GATEWAY_PASS" "$MQTT_BACKEND_PASS"
# 1883 = usuário "mosquitto" dentro do container.
sudo chown 1883:1883 infra/mosquitto/config/passwd
sudo chmod 600 infra/mosquitto/config/passwd

echo "== 6/6 Subindo os containers (o primeiro build demora alguns minutos)"
sudo docker compose up -d --build
# Recarrega o broker caso ele já estivesse rodando com as senhas antigas.
sudo docker compose restart mosquitto

IP=$(curl -fsS --max-time 5 https://ifconfig.me || echo "<IP público da VM>")
cat <<EOF

Pronto.
  Dashboard: http://$IP:8000

Mande para o Pablo colocar no secrets.h do Receptor_Gateway_LORA:
  #define MQTT_BROKER "$IP"
  #define MQTT_PORT 1883
  #define MQTT_USER "gateway"
  #define MQTT_PASS "$MQTT_GATEWAY_PASS"
EOF
