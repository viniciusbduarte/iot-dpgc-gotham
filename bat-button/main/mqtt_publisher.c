#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mqtt_client.h"
#include "sdkconfig.h"

#include "mqtt_publisher.h"

/** @brief Identificador usado nas mensagens de log do publicador. */
static const char *TAG = "PUBLISHER";
static esp_mqtt_client_handle_t client;
static QueueHandle_t button_queue;

#define BUTTON_GPIO GPIO_NUM_32

#ifdef CONFIG_BROKER_URL
#define BROKER_URI CONFIG_BROKER_URL
#else
#define BROKER_URI "mqtt://10.210.205.110:1883"
#endif

#define MQTT_TOPIC "gotham/dpgc/vinicius/batsignal"
#define EVENT_TOPIC "gotham/dpgc/vinicius/bat_button/event"
#define AVAILABILITY_TOPIC "gotham/dpgc/vinicius/bat_button/availability"
#define TELEMETRY_TOPIC "gotham/dpgc/vinicius/bat_button/telemetry"

#define KEEP_ALIVE_INTERVAL_MS 30000
#define MQTT_KEEPALIVE_S 15
#define BUTTON_DEBOUNCE_US 250000
#define BUTTON_SETTLE_MS 20
#define BUTTON_RELEASE_DEBOUNCE_MS 30

static bool mqtt_connected;
static volatile bool signal_on = false;

/**
 * @brief Publica periodicamente a telemetria (heartbeat) do Node A.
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
                                   "{\"device\":\"bat_button\",\"status\":\"ONLINE\",\"uptime_s\":%d}",
                                   uptime_s);
        /* Publica telemetria periódica no tópico dedicado do Node A (QoS 1, sem retenção). */
        esp_mqtt_client_publish(client, TELEMETRY_TOPIC, payload, payload_len, 1, 0);
        ESP_LOGI(TAG, "Telemetria publicada: %s", payload);
    }
}

/**
 * @brief Trata eventos de conexão, desconexão e sincronização de estado MQTT.
 *
 * Ao conectar, anuncia disponibilidade "ONLINE" com retain=1 (complementando o
 * Last Will "OFFLINE") e assina o tópico do Bat-Sinal para sincronizar o estado
 * local com comandos enviados remotamente pelo Home Assistant (incluindo Auto-Off).
 *
 * @param handler_args Argumento definido no registro do callback.
 * @param base Base do evento recebido.
 * @param event_id Identificador do evento MQTT.
 * @param event_data Dados associados ao evento.
 */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        mqtt_connected = true;
        ESP_LOGI(TAG, "Conectado ao broker: %s", BROKER_URI);
        /* Anuncia disponibilidade ONLINE com retain=1 para o Home Assistant. */
        esp_mqtt_client_publish(client, AVAILABILITY_TOPIC, "ONLINE", 0, 1, 1);
        /* Assina o tópico principal para sincronizar o estado com comandos do Home Assistant. */
        esp_mqtt_client_subscribe(client, MQTT_TOPIC, 1);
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
        if ((event->data_len == (int)strlen("BAT_SIGNAL_ON") &&
             strncmp(event->data, "BAT_SIGNAL_ON", event->data_len) == 0) ||
            (event->data_len == 1 && event->data[0] == '1')) {
            signal_on = true;
            ESP_LOGI(TAG, "Estado sincronizado: BAT_SIGNAL_ON");
        } else if ((event->data_len == (int)strlen("BAT_SIGNAL_OFF") &&
                    strncmp(event->data, "BAT_SIGNAL_OFF", event->data_len) == 0) ||
                   (event->data_len == 1 && event->data[0] == '0')) {
            signal_on = false;
            ESP_LOGI(TAG, "Estado sincronizado: BAT_SIGNAL_OFF");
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
 * @brief Enfileira o acionamento do botão a partir da interrupção GPIO.
 *
 * @param arg Argumento associado ao handler da interrupção.
 */
static void IRAM_ATTR button_isr_handler(void *arg)
{
    int button_level = gpio_get_level(BUTTON_GPIO);
    BaseType_t higher_priority_task_woken = pdFALSE;
    xQueueSendFromISR(button_queue, &button_level, &higher_priority_task_woken);
    if (higher_priority_task_woken) {
        portYIELD_FROM_ISR();
    }
}

/**
 * @brief Publica no MQTT cada mudança de estado solicitada pelo botão físico.
 *
 * Aplica debounce por software (250 ms) para evitar repiques mecânicos.
 * Publica o novo estado com retain=1 no tópico principal e um evento não retido
 * no tópico do botão físico para disparar a automação de alerta no Home Assistant.
 *
 * @param pvParameters Parâmetros da tarefa, não utilizados.
 */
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
            continue;
        }
        last_press_us = now_us;

        if (!mqtt_connected) {
            ESP_LOGW(TAG, "Mensagem descartada: cliente MQTT desconectado");
        } else {
            signal_on = !signal_on;
            const char *payload = signal_on ? "BAT_SIGNAL_ON" : "BAT_SIGNAL_OFF";

            /* Publica o novo estado do Bat-Sinal com QoS 1 e retain=1 para persistência. */
            int message_id = esp_mqtt_client_publish(client, MQTT_TOPIC, payload, 0, 1, 1);
            if (message_id < 0) {
                ESP_LOGE(TAG, "Falha ao publicar estado: %s", payload);
            } else {
                /* Publica evento dedicado de acionamento físico (retain=0) para o alerta do Home Assistant. */
                esp_mqtt_client_publish(client, EVENT_TOPIC, payload, 0, 1, 0);
                ESP_LOGI(TAG, "Acionamento físico publicado (retain=1): %s", payload);
            }
        }

        /* Aguarda o botão ser solto para evitar múltiplos disparos no repique. */
        while (gpio_get_level(BUTTON_GPIO) == 1) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        vTaskDelay(pdMS_TO_TICKS(BUTTON_RELEASE_DEBOUNCE_MS));
        xQueueReset(button_queue);
    }
}

/**
 * @brief Inicializa o cliente MQTT (com LWT), a telemetria e o botão físico.
 */
void mqtt_publisher_start(void)
{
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

    gpio_config_t button_config = {
        .pin_bit_mask = 1ULL << BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_POSEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&button_config));
    button_queue = xQueueCreate(10, sizeof(int));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(BUTTON_GPIO, button_isr_handler, NULL));
    xTaskCreate(button_publish_task, "button_publish_task", 4096, NULL, 5, NULL);
}
