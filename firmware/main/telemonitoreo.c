#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "config.h"
#include "comun.h"
#include "tareas.h"
#include "servo.h"

static const char *TAG = "MAIN";

/* Aqui VIVEN las colas y los handles (en comun.h solo estan anunciados) */
QueueHandle_t q_telemetria;
QueueHandle_t q_comandos;
QueueHandle_t mb_vitales;
QueueHandle_t mb_actuador;
TaskHandle_t  h_tarea_a = NULL;
TaskHandle_t  h_tarea_b = NULL;
TaskHandle_t  h_tarea_c = NULL;

void app_main(void)
{
    /* 1) hardware */
    gpio_reset_pin(PIN_TP_TAREA_A);
    gpio_set_direction(PIN_TP_TAREA_A, GPIO_MODE_OUTPUT);

    gpio_config_t sw = {
        .pin_bit_mask = 1ULL << PIN_SWITCH, .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE, .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    ESP_ERROR_CHECK(gpio_config(&sw));
    servo_init();

    /* 2) colas y buzones (antes que las tareas) */
    q_telemetria = xQueueCreate(LARGO_COLA_TEL, sizeof(telemetria_t));
    q_comandos   = xQueueCreate(LARGO_COLA_CMD, sizeof(comando_t));
    mb_vitales   = xQueueCreate(1, sizeof(vitales_t));
    mb_actuador  = xQueueCreate(1, sizeof(estado_valvula_t));
    if (!q_telemetria || !q_comandos || !mb_vitales || !mb_actuador) {
        ESP_LOGE(TAG, "No se pudieron crear las colas/buzones");
        return;
    }

    /* 3) tareas: se guardan los handles de A, B y C para la tarea E */
    xTaskCreatePinnedToCore(tarea_supervisor,     "tarea_E", PILA_TAREA_E, NULL, PRIO_TAREA_E, NULL,       NUCLEO_RED);
    xTaskCreatePinnedToCore(tarea_consola_prueba, "consola", PILA_CONSOLA, NULL, PRIO_CONSOLA, NULL,       NUCLEO_RED);
    xTaskCreatePinnedToCore(tarea_comunicaciones, "tarea_C", PILA_TAREA_C, NULL, PRIO_TAREA_C, &h_tarea_c, NUCLEO_RED);
    xTaskCreatePinnedToCore(tarea_control,        "tarea_B", PILA_TAREA_B, NULL, PRIO_TAREA_B, &h_tarea_b, NUCLEO_TIEMPO_REAL);
    xTaskCreatePinnedToCore(tarea_muestreo,       "tarea_A", PILA_TAREA_A, NULL, PRIO_TAREA_A, &h_tarea_a, NUCLEO_TIEMPO_REAL);

    ESP_LOGI(TAG, "Teclas: 'a' abrir | 'c' cerrar | 'u' volver a automatico");
}
