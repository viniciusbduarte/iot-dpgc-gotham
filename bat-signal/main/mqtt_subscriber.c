#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mqtt_client.h"
#include "sdkconfig.h"

#include "mqtt_subscriber.h"

#define LED_GPIO GPIO_NUM_2

#ifdef CONFIG_BROKER_URL
#define BROKER_URI CONFIG_BROKER_URL
#else
#define BROKER_URI "mqtt://10.210.205.110:1883"
#endif

#define MQTT_TOPIC "gotham/dpgc/vinicius/batsignal"
#define AVAILABILITY_TOPIC "gotham/dpgc/vinicius/bat_signal/availability"
#define TELEMETRY_TOPIC "gotham/dpgc/vinicius/bat_signal/telemetry"

#define KEEP_ALIVE_INTERVAL_MS 30000
#define MQTT_KEEPALIVE_S 15

static const char *TAG = "SUBSCRIBER";
static esp_mqtt_client_handle_t client;
static bool mqtt_connected;

/**
 * @brief Publica periodicamente a telemetria (heartbeat) do Node B.
 *
 * A tarefa aguarda 30 segundos entre as publicações e envia o tempo ativo
 * (uptime) em JSON enquanto o cliente MQTT estiver conectado.
 *
 * @param pvParameters Parâmetros da tarefa, não utilizados.
 */
static void keep_alive_task(void *pvParameters)
{
    char payload[96];

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(KEEP_ALIVE_INTERVAL_MS));

        if (!mqtt_connected) {
            continue;
        }

        int uptime_s = (int)(esp_timer_get_time() / 1000000);
        int payload_len = snprintf(payload, sizeof(payload),
                                   "{\"device\":\"bat_signal\",\"status\":\"ONLINE\",\"uptime_s\":%d}",
                                   uptime_s);
        /* Publica telemetria periódica no tópico dedicado do Node B (QoS 1, sem retenção). */
        esp_mqtt_client_publish(client, TELEMETRY_TOPIC, payload, payload_len, 1, 0);
        ESP_LOGI(TAG, "Telemetria publicada: %s", payload);
    }
}

/**
 * @brief Processa conexão, desconexão e comandos recebidos via MQTT.
 *
 * Ao conectar, anuncia disponibilidade "ONLINE" com retain=1 (complementando o
 * Last Will "OFFLINE") e assina o tópico do Bat-Sinal para receber tanto o
 * estado retido quanto comandos do Node A ou do Home Assistant.
 *
 * @param handler_args Argumento definido no registro do callback.
 * @param base Base do evento recebido.
 * @param event_id Identificador do evento MQTT.
 * @param event_data Dados associados ao evento MQTT.
 */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;
    esp_mqtt_client_handle_t mqtt_client = event->client;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        mqtt_connected = true;
        ESP_LOGI(TAG, "Conectado ao broker: %s", BROKER_URI);
        /* Anuncia disponibilidade ONLINE com retain=1 para o Home Assistant. */
        esp_mqtt_client_publish(mqtt_client, AVAILABILITY_TOPIC, "ONLINE", 0, 1, 1);
        /* Assina os comandos de controle do Bat-Sinal com QoS 1. */
        esp_mqtt_client_subscribe(mqtt_client, MQTT_TOPIC, 1);
        break;
    case MQTT_EVENT_DISCONNECTED:
        mqtt_connected = false;
        ESP_LOGW(TAG, "Desconectado do broker");
        break;
    case MQTT_EVENT_DATA:
        if (event->topic_len != (int)strlen(MQTT_TOPIC) ||
            strncmp(event->topic, MQTT_TOPIC, event->topic_len) != 0) {
            break;
        }
        ESP_LOGI(TAG, "TOPIC=%.*s DATA=%.*s",
                 event->topic_len, event->topic,
                 event->data_len, event->data);
        if ((event->data_len == (int)strlen("BAT_SIGNAL_ON") &&
             strncmp(event->data, "BAT_SIGNAL_ON", event->data_len) == 0) ||
            (event->data_len == 1 && event->data[0] == '1')) {
            gpio_set_level(LED_GPIO, 1);
            ESP_LOGI(TAG, "[ALERTA] Bat-Sinal Ativado! O Cavaleiro das Trevas foi convocado.");
        } else if ((event->data_len == (int)strlen("BAT_SIGNAL_OFF") &&
                    strncmp(event->data, "BAT_SIGNAL_OFF", event->data_len) == 0) ||
                   (event->data_len == 1 && event->data[0] == '0')) {
            gpio_set_level(LED_GPIO, 0);
            ESP_LOGI(TAG, "[INFO] Bat-Sinal Desativado.");
        }
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGE(TAG, "Erro no transporte MQTT");
        break;
    default:
        break;
    }
}

/**
 * @brief Inicializa o pino do LED, o cliente MQTT (com LWT) e a telemetria.
 */
void mqtt_subscriber_start(void)
{
    gpio_reset_pin(LED_GPIO);
    gpio_set_direction(LED_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_level(LED_GPIO, 0);

    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = BROKER_URI,
        .session.keepalive = MQTT_KEEPALIVE_S,
        .session.last_will = {
            .topic = AVAILABILITY_TOPIC,
            .msg = "OFFLINE",
            .msg_len = sizeof("OFFLINE") - 1,
            .qos = 1,
            .retain = 1,
        },
    };

    /* Cria o cliente MQTT apontando para o broker Mosquitto em Docker com LWT configurado. */
    client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(client);
    xTaskCreate(keep_alive_task, "keep_alive_task", 4096, NULL, 5, NULL);
}
