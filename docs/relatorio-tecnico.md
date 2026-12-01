# Relatório Técnico — Projeto Final de IoT (2026.2)
## A Central de Comando de Gotham no Home Assistant

**Disciplina:** Internet das Coisas (IoT) — 2026.2  
**Projeto:** Migração e Evolução do Sistema de Controle do Bat-Sinal (DPGC) para Home Assistant em Docker  
**Aluno:** Vinicius Batista Duarte — **Matrícula:** `202411250040`  
**Data da Entrega / Apresentação:** 01/12/2026  
**Repositório GitHub:** `https://github.com/viniciusbduarte/iot-dpgc-gotham` (branch `projeto-4-home-assistant`; versão anterior do Projeto 3 arquivada na branch `projeto-3-gateway`)  
**Versão em PDF (LaTeX):** [`relatorio-tecnico.pdf`](relatorio-tecnico.pdf) | **Fonte LaTeX:** [`relatorio-tecnico.tex`](relatorio-tecnico.tex)

---

## 1. Introdução e Objetivos

A evolução de sistemas de Internet das Coisas (IoT) de protótipos artesanais para soluções sustentáveis em ambientes residenciais, prediais ou industriais exige padronização de mensageria, observabilidade, persistência de estado e facilidade de implantação. No Projeto 3 da disciplina, o sistema de acionamento do Bat-Sinal do Departamento de Polícia de Gotham City (DPGC) utilizava um gateway Linux externo (Raspberry Pi) com broker Mosquitto, script Python customizado, banco de séries temporais InfluxDB e integração externa com a plataforma Adafruit IO.

Neste **Projeto Final (2026.2)**, o sistema foi migrado e evoluído para uma arquitetura moderna, portátil e profissional baseada em **contêineres Docker** executados diretamente no notebook do grupo, unificando:

1. **Camada de Borda (ESP32 e ESP32-S3 em C / ESP-IDF v6.1.1):** reaproveitamento integral da montagem física do **Node A (Bat-Button — ESP32 clássico, `GPIO 32`)** e do **Node B (Bat-Sinal — ESP32-S3, `GPIO 2`)**, aprimorados com configuração parametrizada do broker (`Kconfig`), detecção confiável de quedas por **Last Will and Testament (LWT)**, debounce robusto no botão físico e separação de evento físico para automações críticas.
2. **Camada de Mensageria (Eclipse Mosquitto 2 via Docker):** broker MQTT com persistência em disco habilitada, assegurando retenção (`retain=true`) do último estado real do Bat-Sinal mesmo após reinicializações.
3. **Camada de Automação, Histórico e Interface (Home Assistant Core via Docker):** substituição do gateway customizado, do InfluxDB externo e do dashboard na nuvem por uma plataforma unificada com banco **SQLite nativo (`recorder`)**, **Dashboard Lovelace tático da Batcaverna** e **regras declarativas de automação em YAML**.

---

## 2. Arquitetura do Sistema e Infraestrutura Docker

### 2.1 Visão Geral da Arquitetura

Toda a camada servidora opera isolada em uma rede Docker bridge (`gotham-net`) dentro do computador do grupo, expondo apenas as portas estritamente necessárias à rede Wi-Fi da bancada (`1883/TCP` para comunicação MQTT com os microcontroladores ESP32 e `8123/TCP` para acesso à interface Web / Home Assistant Companion App).

```mermaid
flowchart LR
    subgraph Edge["Camada de Borda — Bancada (ESP32 / ESP32-S3)"]
        A["Node A: bat-button (ESP32)<br/>Botão GPIO 32 + Debounce 250 ms<br/>LWT (keepalive 15s) + Heartbeat 30s"]
        B["Node B: bat-signal (ESP32-S3)<br/>LED / Relé GPIO 2<br/>LWT (keepalive 15s) + Heartbeat 30s"]
    end

    subgraph Host["Notebook do Grupo — Docker Compose (gotham-net)"]
        M["Eclipse Mosquitto 2<br/>Porta 1883 (MQTT) / 9001 (WS)<br/>persistence true"]
        HA["Home Assistant Core<br/>Porta 8123 (HTTP)<br/>SQLite Native Recorder + Lovelace"]
    end

    U["Operador / Comissário Gordon<br/>Dashboard Web / Companion App"]

    A -- "PUB batsignal (QoS 1, retain=1)<br/>PUB bat_button/event (QoS 1, retain=0)<br/>PUB bat_button/availability (retain=1)" --> M
    M -- "SUB batsignal (sincronização)" --> A
    M -- "SUB batsignal" --> B
    B -- "PUB bat_signal/availability (retain=1)<br/>PUB bat_signal/telemetry" --> M
    M <--> HA
    HA <--> U
```

### 2.2 Comparativo: Arquitetura Anterior vs. Nova Arquitetura

| Dimensão | Projeto 3 (Branch `projeto-3-gateway`) | Projeto Final (Branch `projeto-4-home-assistant`) |
|---|---|---|
| **Infraestrutura Central** | Raspberry Pi físico + serviços `systemd` | Contêineres Docker (`docker-compose.yml`) no notebook |
| **Broker MQTT** | Mosquitto instalado via `apt` | Contêiner `eclipse-mosquitto:2` com persistência em volume |
| **Banco de Histórico** | InfluxDB 1.x separado + script Python | SQLite nativo embutido no Home Assistant (`recorder`) |
| **Dashboard e Controle** | Adafruit IO (dependente de internet) | Home Assistant Lovelace local (zero dependência de nuvem) |
| **Monitoramento de Saúde** | Keep-alive periódico em tópico único sem LWT | Tópicos individuais de `availability` com **MQTT LWT** (`OFFLINE` imediato) + telemetria de uptime |
| **Regras de Automação** | Inexistentes (somente repasse de estado) | Automações nativas YAML (Auto-Off 30 s, Alerta de Botão Físico e Alerta de Nó Offline) |

### 2.3 Orquestração em Contêineres (`docker-compose.yml` e `mosquitto.conf`)

A utilização de uma rede bridge dedicada (`gotham-net`) com mapeamento explícito de portas (`ports`) foi adotada por garantir compatibilidade plena com **Docker Desktop no Windows**, macOS e Linux — evitando a limitação conhecida do modo `network_mode: host` em ambientes Windows. Dentro da rede interna do Docker, o Home Assistant conecta-se ao broker diretamente pelo DNS de serviço `mosquitto:1883`.

```yaml
services:
  mosquitto:
    image: eclipse-mosquitto:2
    container_name: gotham-mosquitto
    restart: unless-stopped
    ports:
      - "1883:1883"
      - "9001:9001"
    volumes:
      - ./mosquitto/config:/mosquitto/config
      - ./mosquitto/data:/mosquitto/data
      - ./mosquitto/log:/mosquitto/log
    networks:
      - gotham-net

  homeassistant:
    image: ghcr.io/home-assistant/home-assistant:stable
    container_name: gotham-homeassistant
    restart: unless-stopped
    depends_on:
      - mosquitto
    environment:
      - TZ=America/Sao_Paulo
    ports:
      - "8123:8123"
    volumes:
      - ./homeassistant/config:/config
    networks:
      - gotham-net

networks:
  gotham-net:
    driver: bridge
```

No arquivo `mosquitto.conf`, o parâmetro `persistence true` aponta para `/mosquitto/data/`, assegurando que todas as mensagens marcadas com `retain=true` sobrevivam à reinicialização do contêiner do broker:

```conf
listener 1883 0.0.0.0
protocol mqtt
listener 9001 0.0.0.0
protocol websockets
allow_anonymous true
persistence true
persistence_location /mosquitto/data/
log_dest stdout
```

![Docker Desktop com os contêineres Mosquitto e Home Assistant em execução e logs MQTT reais](imagens/docker.png)

![Montagem física na bancada com Node A (ESP32 + push-button) e Node B (ESP32-S3 + LED)](imagens/protoboard.jpg)

---

## 3. Árvore de Tópicos MQTT, QoS, Retain e LWT

Para suportar controle bidirecional sem conflitos, detecção de acionamento físico e diagnóstico individual de cada microcontrolador, a árvore de tópicos foi estruturada sob o namespace `gotham/dpgc/vinicius/`:

```text
gotham/
└── dpgc/
    └── vinicius/
        ├── batsignal                     # Estado/comando principal do Bat-Sinal (retain=1)
        ├── bat_button/
        │   ├── event                     # Evento exclusivo de clique físico no Node A (retain=0)
        │   ├── availability              # Saúde ONLINE/OFFLINE do Node A via LWT (retain=1)
        │   └── telemetry                 # Heartbeat JSON com uptime_s a cada 30s (retain=0)
        └── bat_signal/
            ├── availability              # Saúde ONLINE/OFFLINE do Node B via LWT (retain=1)
            └── telemetry                 # Heartbeat JSON com uptime_s a cada 30s (retain=0)
```

### 3.1 Especificação Detalhada dos Tópicos

| Tópico | Publicador | Assinante(s) | Payload | QoS | Retain | Justificativa de Projeto |
|---|---|---|---|---|---|---|
| `gotham/dpgc/vinicius/batsignal` | Node A e Home Assistant | Node B, Node A, Home Assistant | `BAT_SIGNAL_ON` / `BAT_SIGNAL_OFF` | 1 | `true` | Garante entrega confiável e restauração imediata do estado real quando o Home Assistant ou qualquer ESP32 reinicia. |
| `gotham/dpgc/vinicius/bat_button/event` | Node A | Home Assistant | `BAT_SIGNAL_ON` / `BAT_SIGNAL_OFF` | 1 | `false` | Permite diferenciar com 100% de precisão um acionamento físico do Comissário Gordon de um clique virtual no dashboard. `retain=false` evita disparos falsos ao reiniciar o HA. |
| `gotham/dpgc/vinicius/bat_button/availability` | Node A / Broker (LWT) | Home Assistant | `ONLINE` / `OFFLINE` | 1 | `true` | Monitoramento contínuo de disponibilidade do Node A. |
| `gotham/dpgc/vinicius/bat_signal/availability` | Node B / Broker (LWT) | Home Assistant | `ONLINE` / `OFFLINE` | 1 | `true` | Monitoramento contínuo de disponibilidade do Node B. |
| `gotham/dpgc/vinicius/bat_button/telemetry` | Node A (30 s) | Home Assistant | `{"device":"bat_button","status":"ONLINE","uptime_s":120}` | 1 | `false` | Prova periódica de atividade e monitoramento do tempo de operação contínua. |
| `gotham/dpgc/vinicius/bat_signal/telemetry` | Node B (30 s) | Home Assistant | `{"device":"bat_signal","status":"ONLINE","uptime_s":120}` | 1 | `false` | Prova periódica de atividade e monitoramento do tempo de operação contínua. |

### 3.2 Fluxo Bidirecional e Sincronização de Estado

```mermaid
sequenceDiagram
    participant Gordon as Node A (Bat-Button)
    participant Broker as Mosquitto (Docker)
    participant HA as Home Assistant
    participant LED as Node B (Bat-Sinal)

    Note over Gordon,LED: 1. Acionamento Físico pelo Comissário Gordon
    Gordon->>Broker: PUB batsignal = BAT_SIGNAL_ON (QoS 1, retain=1)
    Gordon->>Broker: PUB bat_button/event = BAT_SIGNAL_ON (QoS 1, retain=0)
    Broker->>LED: Entrega BAT_SIGNAL_ON → Liga GPIO 2
    Broker->>HA: Atualiza light.bat_sinal = ON + Grava SQLite
    Broker->>HA: Entrega bat_button/event → Dispara Automação 2A (Notificação)

    Note over Gordon,LED: 2. Automação 1 — Desligamento Automático após 30s
    HA->>Broker: PUB batsignal = BAT_SIGNAL_OFF (QoS 1, retain=1)
    Broker->>LED: Entrega BAT_SIGNAL_OFF → Desliga GPIO 2
    Broker->>Gordon: Entrega BAT_SIGNAL_OFF → Sincroniza signal_on = false
    HA->>HA: Cria Notificação Persistente de Segurança
```

---

## 4. Implementação dos Nós Embarcados (ESP-IDF v6.1.1)

Os nós utilizam **ESP32 clássico** (Node A — `bat-button`) e **ESP32-S3** (Node B — `bat-signal`) programados em C com **ESP-IDF v6.1.1** e o componente oficial `esp-mqtt`. O endereço IP do broker foi desacoplado do código-fonte por meio de `CONFIG_BROKER_URL` em `Kconfig.projbuild`, permitindo reendereçamento rápido na bancada via `idf.py menuconfig`.

### 4.1 Node A — Bat-Button (`bat-button/main/mqtt_publisher.c`)

Principais evoluções implementadas no Node A:
- **Last Will and Testament (LWT) com `keepalive = 15 s`**: ao estabelecer a sessão MQTT, o Node A registra o testamento `OFFLINE` (QoS 1, `retain=1`) em `gotham/dpgc/vinicius/bat_button/availability`. Em desconexões abruptas (perda de energia ou queda de Wi-Fi), o broker detecta a ausência de `PINGREQ` em ~1,5× o intervalo de keepalive (~22,5 s) e publica automaticamente `OFFLINE`.
- **Sincronização bidirecional**: o Node A assina `gotham/dpgc/vinicius/batsignal` e atualiza sua variável interna `signal_on` sempre que o estado é alterado pelo dashboard do Home Assistant ou pela Automação 1 (Auto-Off), impedindo que o próximo clique físico fique invertido.
- **Debounce robusto de software (`250 ms` + estabilização de `20 ms` + espera de soltura)**: filtra repiques mecânicos na pressão e na soltura do push-button em `GPIO 32` utilizando `esp_timer_get_time()` e `xQueueReset()`.
- **Evento físico dedicado**: além de publicar o novo estado com `retain=1` em `batsignal`, envia um pulso não retido em `bat_button/event` para acionar a Automação 2A.

Trecho comentado do núcleo de inicialização e publicação (`bat-button/main/mqtt_publisher.c`):

```c
/* Configuração do cliente MQTT com Last Will and Testament (LWT) */
esp_mqtt_client_config_t mqtt_cfg = {
    .broker.address.uri = BROKER_URI,          /* Definido via CONFIG_BROKER_URL (menuconfig) */
    .session.keepalive = MQTT_KEEPALIVE_S,     /* 15 s → detecção de queda em ~22 s */
    .session.last_will = {
        .topic = AVAILABILITY_TOPIC,           /* gotham/dpgc/vinicius/bat_button/availability */
        .msg = "OFFLINE",
        .msg_len = sizeof("OFFLINE") - 1,
        .qos = 1,
        .retain = 1,
    },
};

/* Tarefa de publicação com estabilização (20 ms), debounce (250 ms) e espera de soltura */
static void button_publish_task(void *pvParameters)
{
    int button_event;
    int64_t last_press_us = 0;

    while (xQueueReceive(button_queue, &button_event, portMAX_DELAY)) {
        vTaskDelay(pdMS_TO_TICKS(BUTTON_SETTLE_MS));
        if (gpio_get_level(BUTTON_GPIO) != 1) {
            xQueueReset(button_queue);
            continue;
        }

        int64_t now_us = esp_timer_get_time();
        if ((now_us - last_press_us) < BUTTON_DEBOUNCE_US) {
            xQueueReset(button_queue);
            continue; /* Descarta repiques mecânicos dentro da janela de 250 ms */
        }
        last_press_us = now_us;

        if (!mqtt_connected) {
            ESP_LOGW(TAG, "Mensagem descartada: cliente MQTT desconectado");
        } else {
            signal_on = !signal_on;
            const char *payload = signal_on ? "BAT_SIGNAL_ON" : "BAT_SIGNAL_OFF";

            /* Estado principal retido (retain=1) para sincronia com Node B e Home Assistant */
            int message_id = esp_mqtt_client_publish(client, MQTT_TOPIC, payload, 0, 1, 1);
            if (message_id >= 0) {
                /* Evento físico não retido (retain=0) para disparar a Automação 2A */
                esp_mqtt_client_publish(client, EVENT_TOPIC, payload, 0, 1, 0);
            }
        }

        while (gpio_get_level(BUTTON_GPIO) == 1) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        vTaskDelay(pdMS_TO_TICKS(BUTTON_RELEASE_DEBOUNCE_MS));
        xQueueReset(button_queue);
    }
}
```

### 4.2 Node B — Bat-Sinal (`bat-signal/main/mqtt_subscriber.c`)

Principais evoluções implementadas no Node B:
- Inicialização determinística do atuador (`GPIO 2` em nível baixo no boot até receber a mensagem retida do broker).
- Configuração simétrica de **LWT** (`gotham/dpgc/vinicius/bat_signal/availability`, `OFFLINE`, QoS 1, `retain=1`, `keepalive = 15 s`) e anúncio imediato de `ONLINE` no evento `MQTT_EVENT_CONNECTED`.
- Validação do tópico em `MQTT_EVENT_DATA` antes de alterar o estado lógico do pino `LED_GPIO`.
- Publicação de telemetria JSON de uptime a cada 30 s em `gotham/dpgc/vinicius/bat_signal/telemetry`.

```c
case MQTT_EVENT_CONNECTED:
    mqtt_connected = true;
    /* Anuncia disponibilidade ONLINE com retain=1 para o Home Assistant */
    esp_mqtt_client_publish(mqtt_client, AVAILABILITY_TOPIC, "ONLINE", 0, 1, 1);
    /* Assina o tópico de comando/estado do Bat-Sinal com QoS 1 */
    esp_mqtt_client_subscribe(mqtt_client, MQTT_TOPIC, 1);
    break;
```

*(O código-fonte integral e comentado de ambos os módulos encontra-se nos diretórios `bat-button/main/` e `bat-signal/main/` do repositório.)*

---

## 5. Configuração do Home Assistant, Dashboard e Automações

### 5.1 Entidades MQTT e Persistência de Histórico (`configuration.yaml`)

Optou-se por modelar o Bat-Sinal no domínio `light` (`light.bat_sinal`) por representar semanticamente um refletor luminoso e fornecer destaque visual nativo no Lovelace (transição automática de cor do ícone `mdi:bat` para amarelo/dourado quando ativo). Os sensores de conectividade utilizam `device_class: connectivity` para exibição intuitiva de status Online/Offline.

```yaml
recorder:
  purge_keep_days: 7
  commit_interval: 5

mqtt:
  light:
    - name: "Bat-Sinal"
      unique_id: "gotham_dpgc_bat_sinal"
      icon: "mdi:bat"
      command_topic: "gotham/dpgc/vinicius/batsignal"
      state_topic: "gotham/dpgc/vinicius/batsignal"
      payload_on: "BAT_SIGNAL_ON"
      payload_off: "BAT_SIGNAL_OFF"
      qos: 1
      retain: true
      optimistic: false

  binary_sensor:
    - name: "Node A - Bat-Button"
      unique_id: "gotham_dpgc_node_a_status"
      state_topic: "gotham/dpgc/vinicius/bat_button/availability"
      payload_on: "ONLINE"
      payload_off: "OFFLINE"
      device_class: connectivity
      qos: 1

    - name: "Node B - Bat-Sinal"
      unique_id: "gotham_dpgc_node_b_status"
      state_topic: "gotham/dpgc/vinicius/bat_signal/availability"
      payload_on: "ONLINE"
      payload_off: "OFFLINE"
      device_class: connectivity
      qos: 1
```

### 5.2 Painel de Comando da Batcaverna (`dashboards/batcaverna.yaml`)

O dashboard foi estruturado em YAML e registrado na barra lateral do Home Assistant (`lovelace-batcaverna`) contendo:
1. Cartão Markdown dinâmico com status textual em tempo real (Jinja2).
2. Botão tático principal vinculado a `light.bat_sinal` com `state_color: true`.
3. Cartão de saúde exibindo conectividade (`ONLINE`/`OFFLINE`), última alteração e tempo ativo (`uptime_s`) de ambos os ESP32.
4. Gráfico `history-graph` configurado para as últimas **24 horas** (`hours_to_show: 24`), alimentado pelo banco SQLite nativo.
5. Cartão `logbook` para auditoria rápida dos eventos recentes.

![Dashboard da Batcaverna com entidades, histórico 24h preenchido, Logbook e notificações](imagens/dashboard.png)

### 5.3 Regras de Automação (`automations.yaml`)

Foram implementadas três regras declarativas cobrindo todos os cenários operacionais e de falha:

```yaml
- id: gotham_auto_off_bat_sinal
  alias: "Segurança: Desligar Bat-Sinal após 30 segundos"
  triggers:
    - trigger: state
      entity_id: light.bat_sinal
      to: "on"
      for:
        seconds: 30
  actions:
    - action: light.turn_off
      target:
        entity_id: light.bat_sinal
    - action: persistent_notification.create
      data:
        title: "⏱️ Bat-Sinal Desligado Automaticamente"
        message: "Desligado às {{ now().strftime('%H:%M:%S') }} após 30s para evitar superaquecimento."
        notification_id: gotham_bat_sinal_auto_off
  mode: single

- id: gotham_alerta_acionamento_fisico
  alias: "Alerta Crítico: Bat-Sinal acionado pelo Comissário Gordon"
  triggers:
    - trigger: mqtt
      topic: "gotham/dpgc/vinicius/bat_button/event"
      payload: "BAT_SIGNAL_ON"
  actions:
    - action: persistent_notification.create
      data:
        title: "🚨 ALERTA CRÍTICO DPGC — Bat-Sinal Acionado!"
        message: "Acionamento físico no Node A registrado às {{ now().strftime('%H:%M:%S') }}."
        notification_id: gotham_alerta_acionamento_fisico
  mode: single

- id: gotham_alerta_no_offline
  alias: "Alerta Crítico: Nó ESP32 Offline (LWT)"
  triggers:
    - trigger: state
      entity_id:
        - binary_sensor.node_a_bat_button
        - binary_sensor.node_b_bat_sinal
      to: "off"
      for:
        seconds: 2
  actions:
    - action: persistent_notification.create
      data:
        title: "⚠️ FALHA DE CONECTIVIDADE — Central de Gotham"
        message: "O dispositivo {{ trigger.to_state.name }} ficou OFFLINE às {{ now().strftime('%H:%M:%S') }}."
        notification_id: "gotham_offline_{{ trigger.entity_id }}"
  mode: parallel
```

![Tela de Automações do Home Assistant exibindo as 3 regras ativas, últimos disparos e badge de notificações](imagens/automations.png)

---

## 6. Testes Realizados e Validação

Os testes foram conduzidos em duas etapas: (i) validação lógica em bancada virtual com `mosquitto_pub`/`mosquitto_sub` e `check_config` do Home Assistant; (ii) validação integrada na bancada física com o **Node A (ESP32)** e o **Node B (ESP32-S3)** conectados via Wi-Fi ao notebook executando a stack Docker. Todos os cenários funcionaram integralmente:

| # | Caso de Teste | Procedimento Executado | Resultado Observado | Status |
|---|---|---|---|---|
| **CT-01** | Inicialização da stack Docker | `docker compose up -d` e configuração da integração MQTT (`mosquitto:1883`) | Contêineres saudáveis; Home Assistant acessível em `http://localhost:8123` com entidades carregadas | **Aprovado** |
| **CT-02** | Acionamento físico → Dashboard | Pressionar push-button no Node A (`GPIO 32`) | LED do Node B (`GPIO 2`) acendeu imediatamente; `light.bat_sinal` mudou para `ON` (amarelo) e disparou notificação persistente (Automação 2A) | **Aprovado** |
| **CT-03** | Comando virtual → Hardware | Clicar no botão virtual do Dashboard para ligar/desligar | LED do Node B alternou em tempo real; Node A sincronizou `signal_on` e próximo clique físico não ficou invertido | **Aprovado** |
| **CT-04** | Automação 1 (Segurança / Auto-Off) | Acionar o Bat-Sinal e aguardar 30 segundos sem intervenção | Home Assistant enviou `BAT_SIGNAL_OFF` (`retain=1`), apagou LED no Node B, atualizou dashboard e gerou notificação | **Aprovado** |
| **CT-05** | Persistência (`retain=true`) | Deixar o Bat-Sinal ligado, reiniciar contêiner `homeassistant` e/ou ESP32 Node B | Estado retido preservado em `mosquitto.db` e restaurado automaticamente após reconexão | **Aprovado** |
| **CT-06** | Monitoramento de Saúde (LWT) e Automação 2B | Desconectar alimentação USB do Node A ou Node B | Após ~22 s de timeout, broker publicou `OFFLINE` (LWT), dashboard exibiu nó desconectado e disparou notificação persistente | **Aprovado** |
| **CT-07** | Histórico 24h (SQLite nativo) | Realizar múltiplos ciclos ON/OFF e inspecionar `history-graph` | Barra de histórico e Logbook registraram fielmente cada transição com timestamp local (`America/Sao_Paulo`) | **Aprovado** |

![Demonstração integrada na bancada com LED aceso na protoboard sincronizado ao ícone ativo do Bat-Sinal no monitor](imagens/protoboard-tela.jpg)

---

## 7. Análise de Segurança e Limitações

Embora a solução atenda integralmente aos requisitos funcionais e de agilidade da bancada acadêmica, uma análise crítica evidencia pontos essenciais para endurecimento (*hardening*) antes de qualquer uso em produção:

1. **Ausência de Autenticação e Criptografia no MQTT Local:** O Mosquitto opera com `allow_anonymous true` sobre TCP em texto claro (porta `1883`). Qualquer dispositivo conectado à mesma rede Wi-Fi poderia publicar comandos maliciosos em `gotham/dpgc/vinicius/batsignal` ou forjar mensagens de status.
   - *Mitigação recomendada:* habilitar autenticação por usuário/senha (`password_file` via `mosquitto_passwd`), definir ACLs por cliente/tópico (impedindo, por exemplo, que o Node B publique eventos de botão físico) e habilitar **MQTTS sobre TLS 1.2/1.3 (porta `8883`)** com validação de certificado CA no `esp-mqtt`.
2. **Exposição HTTP sem TLS na Interface Web:** O Home Assistant atende em HTTP na porta `8123` localmente. Em redes compartilhadas, credenciais de sessão trafegam sem criptografia de transporte.
   - *Mitigação recomendada:* publicar o Home Assistant atrás de um proxy reverso (Nginx/Caddy/Traefik) com certificados TLS (HTTPS).
3. **Ponto Único de Falha (SPoF) e Dependência de IP:** Concentrar Mosquitto e Home Assistant no notebook do grupo simplifica a implantação, mas interrompe o sistema se o computador hibernar ou mudar de endereço IP na rede DHCP.
   - *Mitigação recomendada:* reservar IP estático via DHCP pelo endereço MAC do servidor ou usar mDNS (`hostname.local`), migrando os contêineres para um servidor dedicado 24/7 com nobreak (UPS).
4. **Latência de Detecção do LWT:** Com `keepalive = 15 s`, a detecção de desconexão abrupta ocorre em até ~22,5 s (1,5× keepalive segundo a especificação MQTT). Reduzir excessivamente esse intervalo aumentaria o tráfego de controle e o risco de falsos positivos em redes Wi-Fi congestionadas.
5. **Ausência de Confirmação Física de Corrente/Luminosidade no Atuador:** O tópico compartilhado `batsignal` reflete o comando retido; se o LED/relé físico queimar mantendo o ESP32 online, o dashboard ainda o considerará ligado. Em aplicações críticas, recomenda-se realimentação por sensor de corrente ou fotoresistor (LDR) acoplado ao refletor.

---

## 8. Conclusão

A migração da Central de Comando de Gotham para uma arquitetura baseada em **Docker (Eclipse Mosquitto + Home Assistant Core)** demonstrou ganhos expressivos em produtividade, manutenibilidade e recursos nativos quando comparada à pilha fragmentada anterior. Com alterações cirúrgicas e bem estruturadas nos firmwares ESP-IDF — adição de LWT, debounce, parametrização via `Kconfig` e separação do evento de botão físico — foi possível alcançar controle bidirecional síncrono, persistência de estado (`retain=true`), histórico nativo de 24 horas sem banco externo, dashboard tático responsivo e automações de segurança e alerta crítico prontas para operação em tempo real.
