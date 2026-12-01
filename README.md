# Projeto 2: O Servidor Central do DPGC (Gateway de Gotham)

Evolução do sistema de alerta de Gotham City (Projeto 1) com a introdução de um **Gateway Local dedicado** em Linux embarcado (**BeagleBone Black** ou **Raspberry Pi**) hospedando o broker **Eclipse Mosquitto** em rede privada do laboratório:

- **bat-button (Node A):** ESP32 com botão físico de emergência (`GPIO 4`), publica comandos do Bat-Sinal e keep-alive no Servidor Central.
- **bat-signal (Node B):** ESP32 com LED do Bat-Sinal (`GPIO 2`), assina os comandos e envia keep-alive ao Servidor Central.
- **Servidor Central do DPGC (`gateway/`):** BeagleBone Black ou Raspberry Pi executando o broker Mosquitto para centralizar as comunicações táticas.

## Arquitetura

```text
[Node A: bat-button] -- Wi-Fi --> [Roteador Tático] <-- Ethernet/Wi-Fi --> [Gateway DPGC: Mosquitto :1883]
                                         ^                                             |
                                         +------------------- Wi-Fi -------------------+
                                                                                       v
                                                                              [Node B: bat-signal]
```

O projeto utiliza **ESP-IDF**, FreeRTOS, **esp-mqtt** e **Mosquitto** no Linux embarcado.

## Comunicação MQTT

### Broker Central

Os dois firmwares estão configurados pela macro `MQTT_BROKER_URI`:

- URI padrão de exemplo: `mqtt://192.168.1.110:1883`
- Acesso local configurado em [`gateway/gotham.conf`](gateway/gotham.conf) (`listener 1883 0.0.0.0`, `allow_anonymous true`).

Atualize `MQTT_BROKER_URI` em [`bat-button/main/mqtt_publisher.c`](bat-button/main/mqtt_publisher.c) e [`bat-signal/main/mqtt_subscriber.c`](bat-signal/main/mqtt_subscriber.c) com o IP real da BeagleBone Black ou do Raspberry Pi na rede do roteador tático.

### Tópicos

| Tópico | Publicador | Função |
|---|---|---|
| `gotham/dpgc/vinicius/batsignal` | `bat-button` | Envia o estado do botão (`BAT_SIGNAL_ON` / `BAT_SIGNAL_OFF`) |
| `gotham/dpgc/vinicius/status` | Os dois nós | Envia o estado operacional e o uptime (a cada 30 s) |

### Comandos do Bat-Sinal

O Node A alterna entre os seguintes payloads no tópico `gotham/dpgc/vinicius/batsignal`:

```text
BAT_SIGNAL_ON
BAT_SIGNAL_OFF
```

O Node B assina esse tópico e controla o LED:

- `BAT_SIGNAL_ON`: liga o LED conectado ao `GPIO 2`.
- `BAT_SIGNAL_OFF`: desliga o LED conectado ao `GPIO 2`.

### Keep-alive

A cada 30 segundos, cada nó publica no tópico `gotham/dpgc/vinicius/status` um JSON semelhante a:

```json
{
  "device": "bat_button",
  "status": "ONLINE",
  "uptime_s": 120
}
```

Os valores de `device` são `bat_button` (Node A) e `bat_signal` (Node B), com QoS 1 e sem retenção.

## Hardware

- **Node A (`bat-button`):** Botão no `GPIO 4` (pull-up interno habilitado, interrupção na borda de descida).
- **Node B (`bat-signal`):** LED no `GPIO 2` (saída digital).
- **Gateway do DPGC:** BeagleBone Black (Ethernet) ou Raspberry Pi (Ethernet ou Wi-Fi).
- **Rede:** Roteador Wi-Fi tático operando como Access Point privado para os nós ESP32 e conectado ao Gateway.

## Estrutura

```text
iot-dpgc-gotham/
├── README.md
├── .gitignore
├── gateway/
│   └── gotham.conf             # Configuração do Mosquitto para /etc/mosquitto/conf.d/
├── bat-button/
│   └── main/
│       ├── app_main.c
│       ├── mqtt_publisher.c
│       └── mqtt_publisher.h
└── bat-signal/
    └── main/
        ├── app_main.c
        ├── mqtt_subscriber.c
        └── mqtt_subscriber.h
```

## Parte A: Configuração do Servidor Central (BeagleBone Black / Raspberry Pi)

1. **Instalação do Broker:**
   ```bash
   sudo apt update
   sudo apt install -y mosquitto mosquitto-clients
   ```

2. **Identificação na Rede:**
   Conecte o Gateway ao roteador tático (cabo Ethernet na BBB; Ethernet ou Wi-Fi no Raspberry Pi) e verifique seu IP local:
   ```bash
   hostname -I
   # ou: ip a
   ```

3. **Liberação dos Canais de Comunicação:**
   Copie [`gateway/gotham.conf`](gateway/gotham.conf) para `/etc/mosquitto/conf.d/gotham.conf`:
   ```bash
   sudo cp gateway/gotham.conf /etc/mosquitto/conf.d/gotham.conf
   ```
   Conteúdo de `gotham.conf`:
   ```conf
   listener 1883 0.0.0.0
   allow_anonymous true
   ```

4. **Persistência do Serviço:**
   Habilite e reinicie o Mosquitto para iniciar automaticamente no boot:
   ```bash
   sudo systemctl enable --now mosquitto
   sudo systemctl restart mosquitto
   sudo systemctl status mosquitto
   ```

## Parte B: Atualização das Bat-Estações (ESP32)

1. **Reendereçamento de Alertas:**
   Ajuste `#define MQTT_BROKER_URI "mqtt://<IP_DO_GATEWAY>:1883"` em:
   - [`bat-button/main/mqtt_publisher.c`](bat-button/main/mqtt_publisher.c)
   - [`bat-signal/main/mqtt_subscriber.c`](bat-signal/main/mqtt_subscriber.c)

2. **Configuração Wi-Fi e gravação:**
   Configure o SSID e a senha do roteador tático em `Example Connection Configuration` via `idf.py menuconfig` em cada nó:
   ```bash
   # Node B (bat-signal)
   cd bat-signal
   idf.py set-target esp32
   idf.py menuconfig
   idf.py build
   idf.py -p PORT flash monitor

   # Node A (bat-button)
   cd ../bat-button
   idf.py set-target esp32
   idf.py menuconfig
   idf.py build
   idf.py -p PORT flash monitor
   ```

## Desafio Extra: "Caixa-Preta do DPGC" (Auditoria Permanente)

No terminal do Gateway (BeagleBone Black ou Raspberry Pi), registre todos os acionamentos e eventos em arquivo:

```bash
mosquitto_sub -h localhost -t "gotham/dpgc/#" -v | tee -a historico_batsignal.txt
```

> **Dica (Mosquitto 2+):** Para incluir timestamp ISO em cada linha do log, utilize `-F "%I %t %p"`:
> `mosquitto_sub -h localhost -t "gotham/dpgc/#" -F "%I %t %p" | tee -a historico_batsignal.txt`
