# Central de Comando de Gotham no Home Assistant (DPGC)

**Autor:** Vinicius Batista Duarte (`202411250040`) — **Disciplina:** IoT (2026.2)

Sistema IoT completo que integra nós embarcados (**ESP32** e **ESP32-S3** em C com **ESP-IDF v6.1.1**), mensageria **MQTT** (**Eclipse Mosquitto**) e a plataforma profissional de automação **Home Assistant Core** executada em contêineres **Docker** no computador do grupo, oferecendo controle bidirecional do Bat-Sinal, persistência de estado (`retain`), monitoramento de saúde em tempo real (**LWT** + **Heartbeat**), histórico de 24 horas (SQLite nativo), dashboard tático Lovelace e regras automáticas de segurança e alerta crítico.

> **Histórico de Branches:** A versão anterior do Projeto 3 (com Raspberry Pi, `gateway/`, InfluxDB e Adafruit IO) foi preservada integralmente na branch [`projeto-3-gateway`](../../tree/projeto-3-gateway). Esta branch `projeto-4-home-assistant` representa a evolução para o Projeto Final com **Docker + Home Assistant**.

---

## Sumário

1. [Visão Geral e Arquitetura](#1-visão-geral-e-arquitetura)
2. [Estrutura do Repositório](#2-estrutura-do-repositório)
3. [Componentes e Responsabilidades](#3-componentes-e-responsabilidades)
4. [Árvore de Tópicos MQTT e Payloads](#4-árvore-de-tópicos-mqtt-e-payloads)
5. [Dashboard Tático e Automações](#5-dashboard-tático-e-automações)
6. [Como Configurar e Executar](#6-como-configurar-e-executar)
7. [Testes e Simulação via Docker](#7-testes-e-simulação-via-docker)
8. [Entregáveis e Documentação](#8-entregáveis-e-documentação)
9. [Pontos de Atenção e Segurança](#9-pontos-de-atenção-e-segurança)

---

## 1. Visão Geral e Arquitetura

```mermaid
flowchart LR
    subgraph Edge["Camada de Borda (ESP32 / ESP32-S3 na Rede Wi-Fi da Bancada)"]
        A["Node A: bat-button (ESP32)<br/>Botão GPIO 32 + Debounce 250 ms<br/>LWT + Heartbeat 30 s"]
        B["Node B: bat-signal (ESP32-S3)<br/>LED GPIO 2<br/>LWT + Heartbeat 30 s"]
    end

    subgraph Host["Notebook do Grupo (Docker Compose — Rede gotham-net)"]
        M["Eclipse Mosquitto :1883<br/>Persistence ON + Retain + LWT"]
        HA["Home Assistant Core :8123<br/>MQTT + SQLite (Recorder)<br/>Dashboard Batcaverna + Automações"]
    end

    U["Operador / Comissário<br/>Navegador ou Companion App"]

    A -- "PUB batsignal (retain=1)<br/>PUB bat_button/event (retain=0)<br/>PUB bat_button/availability (LWT)" --> M
    M -- "SUB batsignal (sincronia)" --> A
    M -- "SUB batsignal" --> B
    B -- "PUB bat_signal/availability (LWT)<br/>PUB bat_signal/telemetry" --> M
    M <--> HA
    HA <--> U
```

---

## 2. Estrutura do Repositório

```text
iot-dpgc-gotham/
├── docker/                                   # Infraestrutura em contêineres (Notebook)
│   ├── docker-compose.yml                    # Orquestração Mosquitto + Home Assistant Core
│   ├── mosquitto/
│   │   ├── config/mosquitto.conf             # Configuração do broker (porta 1883, retain/persistence)
│   │   ├── data/                             # Persistência local de mensagens retidas
│   │   └── log/                              # Logs locais do broker
│   └── homeassistant/
│       └── config/
│           ├── configuration.yaml            # Entidades MQTT (light, binary_sensor, sensor), recorder e lovelace
│           ├── automations.yaml              # Automações: Auto-Off (30 s), Acionamento Físico e Nó Offline
│           └── dashboards/
│               └── batcaverna.yaml           # Dashboard tático Lovelace da Batcaverna
├── bat-button/                               # Firmware ESP-IDF do Node A (ESP32 — Botão / Publicador MQTT)
│   └── main/
│       ├── app_main.c
│       ├── mqtt_publisher.c                  # Controle bidirecional, debounce, evento físico, LWT e heartbeat
│       ├── mqtt_publisher.h
│       └── Kconfig.projbuild                 # Configuração do IP do broker via menuconfig
├── bat-signal/                               # Firmware ESP-IDF do Node B (ESP32-S3 — LED / Assinante MQTT)
│   └── main/
│       ├── app_main.c
│       ├── mqtt_subscriber.c                 # Acionamento GPIO 2, LWT e heartbeat
│       ├── mqtt_subscriber.h
│       └── Kconfig.projbuild                 # Configuração do IP do broker via menuconfig
├── docs/
│   ├── imagens/                              # Prints e fotos da bancada validada
│   ├── relatorio-tecnico.pdf                 # Relatório técnico final compilado em PDF (LaTeX)
│   ├── relatorio-tecnico.tex                 # Fonte LaTeX do relatório técnico (com diagramas TikZ)
│   ├── relatorio-tecnico.md                  # Relatório técnico em Markdown
│   └── roteiro-video-backup.md               # Roteiro de gravação do vídeo backup
├── .gitignore
└── README.md
```

---

## 3. Componentes e Responsabilidades

| Componente | Onde roda | Função |
|---|---|---|
| **Node A (`bat-button`)** | ESP32 | Lê o botão físico (`GPIO 32`, pull-down interno, borda de subida com estabilização `20 ms`, debounce `250 ms` e aguardo de soltura), alterna o estado do Bat-Sinal com `retain=1`, publica evento físico dedicado (`bat_button/event`), mantém sincronia com comandos remotos do HA, publica LWT (`OFFLINE`) / `ONLINE` e envia telemetria de uptime a cada 30 s. |
| **Node B (`bat-signal`)** | ESP32-S3 | Assina `gotham/dpgc/vinicius/batsignal` e aciona o LED (`GPIO 2`). Publica LWT (`OFFLINE`) / `ONLINE` e telemetria de uptime a cada 30 s. |
| **Eclipse Mosquitto** | Docker (`:1883`) | Broker MQTT central rodando no notebook com `persistence true` para preservar mensagens `retain=true` mesmo após reinícios. |
| **Home Assistant Core** | Docker (`:8123`) | Plataforma central: gerencia a entidade `light.bat_sinal`, sensores de conectividade/uptime, histórico de 24h em SQLite (`recorder`), Dashboard Lovelace e automações YAML. |

---

## 4. Árvore de Tópicos MQTT e Payloads

| Tópico | Publicador | Assinante(s) | Payload | QoS | Retain | Finalidade |
|---|---|---|---|---|---|---|
| `gotham/dpgc/vinicius/batsignal` | Node A e Home Assistant | Node B, Node A e Home Assistant | `BAT_SIGNAL_ON` / `BAT_SIGNAL_OFF` | 1 | `true` | Controle bidirecional e persistência do estado real do Bat-Sinal |
| `gotham/dpgc/vinicius/bat_button/event` | Node A (somente clique físico) | Home Assistant (Automação 2A) | `BAT_SIGNAL_ON` / `BAT_SIGNAL_OFF` | 1 | `false` | Diferenciar acionamento físico pelo Comissário Gordon de comando virtual no dashboard |
| `gotham/dpgc/vinicius/bat_button/availability` | Node A / Broker (LWT) | Home Assistant (`binary_sensor.node_a_bat_button`) | `ONLINE` / `OFFLINE` | 1 | `true` | Status de conectividade em tempo real do Node A (`keepalive=15s`) |
| `gotham/dpgc/vinicius/bat_signal/availability` | Node B / Broker (LWT) | Home Assistant (`binary_sensor.node_b_bat_sinal`) | `ONLINE` / `OFFLINE` | 1 | `true` | Status de conectividade em tempo real do Node B (`keepalive=15s`) |
| `gotham/dpgc/vinicius/bat_button/telemetry` | Node A (a cada 30 s) | Home Assistant (`sensor.node_a_uptime`) | `{"device":"bat_button","status":"ONLINE","uptime_s":120}` | 1 | `false` | Heartbeat periódico e tempo de atividade do Node A |
| `gotham/dpgc/vinicius/bat_signal/telemetry` | Node B (a cada 30 s) | Home Assistant (`sensor.node_b_uptime`) | `{"device":"bat_signal","status":"ONLINE","uptime_s":120}` | 1 | `false` | Heartbeat periódico e tempo de atividade do Node B |

---

## 5. Dashboard Tático e Automações

### Painel de Comando da Batcaverna (`dashboards/batcaverna.yaml`)
Registrado automaticamente na barra lateral do Home Assistant sob o ícone **Batcaverna** (`mdi:bat`), contendo:
- **Banner Dinâmico**: indica visualmente se o Bat-Sinal está ativo ou em standby.
- **Botão Principal (`light.bat_sinal`)**: controle virtual com ícone `mdi:bat` e `state_color: true` (destaca em amarelo/dourado quando ativo).
- **Saúde e Conectividade dos Nós ESP32**: cartões `ONLINE`/`OFFLINE` (LWT) + `uptime_s` de ambos os nós.
- **Gráfico de Histórico (`history-graph`)**: exibe acionamentos e disponibilidade das últimas **24 horas** usando o SQLite nativo (`recorder`).
- **Registro de Eventos (`logbook`)**: linha do tempo legível dos acionamentos e quedas de conexão.

### Regras de Automação (`automations.yaml`)
1. **Automação 1 — Segurança / Economia (`gotham_auto_off_bat_sinal`)**: se `light.bat_sinal` permanecer ligado (`on`) por **30 segundos**, o Home Assistant desliga automaticamente o refletor (`light.turn_off`) e gera uma notificação persistente.
2. **Automação 2A — Alerta Crítico de Acionamento Físico (`gotham_alerta_acionamento_fisico`)**: ao receber `BAT_SIGNAL_ON` no tópico `gotham/dpgc/vinicius/bat_button/event`, gera uma notificação persistente informando o acionamento físico pelo Comissário Gordon (com bloco pronto para integração ao Companion App).
3. **Automação 2B — Alerta Crítico de Conectividade (`gotham_alerta_no_offline`)**: se `Node A` ou `Node B` mudar para `OFFLINE` (via LWT), gera uma notificação persistente identificando o nó afetado e o horário.

---

## 6. Como Configurar e Executar

### 6.1 Subir a Infraestrutura Docker (Notebook)

1. Descubra o endereço IPv4 do notebook na rede Wi-Fi da bancada:
   ```powershell
   ipconfig
   ```
2. (Windows) Libere a porta `1883/TCP` (Mosquitto) — e `8123/TCP`, se for usar o Companion App no celular — no Firewall do Windows (PowerShell como Administrador):
   ```powershell
   New-NetFirewallRule -DisplayName "Gotham MQTT Mosquitto 1883" -Direction Inbound -Protocol TCP -LocalPort 1883 -Action Allow
   New-NetFirewallRule -DisplayName "Gotham Home Assistant 8123" -Direction Inbound -Protocol TCP -LocalPort 8123 -Action Allow
   ```
3. Suba os contêineres Docker:
   ```powershell
   cd docker
   docker compose up -d
   docker compose ps
   ```
4. Acesse o Home Assistant em `http://localhost:8123`, conclua o onboarding inicial e adicione a integração MQTT:
   - **Configurações → Dispositivos e Serviços → Adicionar Integração → MQTT**
   - **Broker**: `mosquitto`
   - **Porta**: `1883`
   - Deixe usuário e senha em branco (`allow_anonymous true`) e conclua.
5. Reinicie o Home Assistant pela interface (**Ferramentas de Desenvolvedor → Verificar configuração → Reiniciar**) para carregar todas as entidades do [`configuration.yaml`](docker/homeassistant/config/configuration.yaml) e o dashboard **Batcaverna** na barra lateral.

### 6.2 Configurar e Gravar os Nós ESP32 (`bat-button` e `bat-signal`)

Em cada diretório (`bat-button/` e `bat-signal/`), configure o Wi-Fi da bancada e o IP do notebook via `idf.py menuconfig`:
- **Example Connection Configuration** → `WiFi SSID` e `WiFi Password`
- **Example Configuration** → `Broker URL` → `mqtt://<IP_DO_NOTEBOOK>:1883`

```bash
# No Node A (bat-button):
idf.py set-target esp32
# No Node B (bat-signal):
idf.py set-target esp32s3

idf.py menuconfig
idf.py build flash monitor
```

---

## 7. Testes e Simulação via Docker

Mesmo antes de conectar os ESP32 físicos, você pode validar toda a stack usando `mosquitto_pub` e `mosquitto_sub` diretamente no contêiner do broker:

```powershell
# 1. Monitorar todos os tópicos de Gotham em tempo real
docker exec -it gotham-mosquitto mosquitto_sub -h localhost -t "gotham/dpgc/vinicius/#" -v

# 2. Simular Node A e Node B conectando (ONLINE com retain)
docker exec gotham-mosquitto mosquitto_pub -h localhost -t "gotham/dpgc/vinicius/bat_button/availability" -m "ONLINE" -q 1 -r
docker exec gotham-mosquitto mosquitto_pub -h localhost -t "gotham/dpgc/vinicius/bat_signal/availability" -m "ONLINE" -q 1 -r

# 3. Simular acionamento físico do Comissário Gordon (dispara Automação 2A e, após 30s, Automação 1)
docker exec gotham-mosquitto mosquitto_pub -h localhost -t "gotham/dpgc/vinicius/batsignal" -m "BAT_SIGNAL_ON" -q 1 -r
docker exec gotham-mosquitto mosquitto_pub -h localhost -t "gotham/dpgc/vinicius/bat_button/event" -m "BAT_SIGNAL_ON" -q 1

# 4. Simular queda de energia no Node B (dispara Automação 2B)
docker exec gotham-mosquitto mosquitto_pub -h localhost -t "gotham/dpgc/vinicius/bat_signal/availability" -m "OFFLINE" -q 1 -r

# 5. Validar configuração YAML do Home Assistant
docker exec gotham-homeassistant python -m homeassistant --script check_config -c /config
```

---

## 8. Entregáveis e Documentação

- **Relatório Técnico (PDF compilado via LaTeX):** [`docs/relatorio-tecnico.pdf`](docs/relatorio-tecnico.pdf)
- **Relatório Técnico (Fonte LaTeX + TikZ):** [`docs/relatorio-tecnico.tex`](docs/relatorio-tecnico.tex)
- **Relatório Técnico (Markdown):** [`docs/relatorio-tecnico.md`](docs/relatorio-tecnico.md)
- **Evidências da Bancada:** [`docs/imagens/`](docs/imagens/)
- **Roteiro do Vídeo Backup:** [`docs/roteiro-video-backup.md`](docs/roteiro-video-backup.md)

---

## 9. Pontos de Atenção e Segurança

- **Rede local e IP dinâmico**: Todos os ESP32 e o notebook precisam estar na mesma sub-rede Wi-Fi. Se o roteador alterar o IPv4 do notebook, atualize `CONFIG_BROKER_URL` nos dois ESP32 (ou configure reserva de IP via DHCP no roteador).
- **Segurança em bancada vs. produção**: O broker Mosquitto utiliza `allow_anonymous true` sem TLS para agilidade em laboratório. Em ambiente de produção, recomenda-se autenticação via `mosquitto_passwd`, ACL por tópico, TLS na porta `8883` e acesso remoto ao Home Assistant atrás de proxy reverso HTTPS.
- **Privacidade no Git**: O arquivo `.gitignore` bloqueia automaticamente `.storage/`, bancos SQLite (`*.db*`), logs e dados de runtime do Mosquitto para evitar vazamento de tokens e arquivos binários no repositório.
