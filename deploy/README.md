# Servidor online (AWS EC2, Free plan)

Uma VM Linux roda o mesmo `docker-compose.yml` do laboratório: Mosquitto, MySQL e backend com dashboard.
A diferença (em `docker-compose.prod.yml`) é que o broker exige usuário e senha e o MySQL não fica exposto para a internet.
Os passos abaixo são da AWS; o `setup.sh` funciona em qualquer VM Ubuntu (Oracle, Azure etc.), só muda onde se abrem as portas.

```
Gateway ESP32 ──MQTT 1883 (usuário gateway)──▶ VM: Mosquitto ─▶ backend ─▶ MySQL
                                               navegador ──8000──▶ dashboard
```

## 1. Criar a VM (uma vez)

1. Crie a conta em <https://aws.amazon.com/free/> e escolha o **Free plan** (não o *Paid plan*): ele usa os créditos de
   boas-vindas e não cobra o cartão; quando os créditos ou os 6 meses acabam, a conta para.
2. No canto superior direito do console, troque a região para **South America (São Paulo) sa-east-1**.
3. **EC2 → Launch instance**:
   - Name: `pa2022`.
   - AMI: **Ubuntu Server 24.04 LTS**.
   - Instance type: **t3.micro** (marcado *Free tier eligible*; 1 GB, o `setup.sh` cria swap).
   - Key pair: **Create new key pair**, tipo RSA, formato `.pem`. O arquivo baixa uma vez só: guarde.
   - Network settings → **Edit**: *Auto-assign public IP* = **Enable**; *Create security group* com três regras:

     | Type | Port | Source |
     |---|---|---|
     | SSH | `22` | **My IP** |
     | Custom TCP | `1883` | Anywhere (`0.0.0.0/0`) |
     | Custom TCP | `8000` | Anywhere (`0.0.0.0/0`) |

   - Storage: **20 GB gp3** (os 8 GB padrão ficam apertados com as imagens do Docker).
4. **Launch instance**, espere o *Instance state* = Running e anote o **Public IPv4 address**.

Cuidados com os créditos:
- **Não pare a instância** sem necessidade: ao ligar de novo o IP público muda, e o gateway precisa ser regravado.
- Crie um alerta em **Billing → Budgets** para acompanhar o gasto dos créditos.
- *My IP* no SSH: se você trocar de rede (ex.: faculdade), edite a regra 22 do security group com o IP novo.

## 2. Instalar e subir (no terminal da VM)

```bash
ssh -i sua-chave.pem ubuntu@IP_DA_VM
git clone https://github.com/taki-html/Ab-.git
cd Ab-
bash deploy/setup.sh
```

Se o repositório for privado, o `git clone` pede usuário e senha: use um *Personal Access Token* do GitHub no lugar da senha.

O script instala o Docker, cria swap, libera as portas no firewall da VM, gera as senhas em `.env`, cria os usuários do broker e sobe tudo.
No fim ele imprime o endereço do dashboard e as quatro linhas para o Pablo.

## 3. Gateway (Pablo)

No `secrets.h` do `Receptor_Gateway_LORA`, troque só as linhas de MQTT pelas que o script imprimiu e grave a placa:

```c
#define MQTT_BROKER "IP_DA_VM"
#define MQTT_PORT 1883
#define MQTT_USER "gateway"
#define MQTT_PASS "senha_impressa_pelo_script"
```

O Wi-Fi continua o mesmo (hotspot `Host_AB` com IP fixo), mas o hotspot precisa ter internet.
No monitor serial deve aparecer `[MQTT] conectado em IP_DA_VM:1883`, e no `/health` do gateway `"mqtt_online": true`.

## 4. Conferir

```bash
sudo docker compose ps                        # os três containers "running"/"healthy"
sudo docker compose logs -f backend           # cada pacote do gateway aparece aqui
sudo docker compose exec backend python tools/fake-node.py --pacotes 3   # teste sem a placa
```

E no navegador: `http://IP_DA_VM:8000`.

## Dia a dia

| O quê | Comando (dentro de `~/Ab-`) |
|---|---|
| Atualizar o código | `git pull && bash deploy/setup.sh` |
| Ver senhas | `cat .env` |
| Parar | `sudo docker compose down` |
| Apagar o banco e recomeçar | `sudo docker compose down -v && bash deploy/setup.sh` |

O `.env` e o `infra/mosquitto/config/passwd` só existem na VM e não vão para o git.
Rodar o `setup.sh` de novo mantém as mesmas senhas.

**Limite conhecido:** o dashboard (porta 8000) é público e não tem login. Ele só mostra leituras, mas quem souber o IP consegue ver.
