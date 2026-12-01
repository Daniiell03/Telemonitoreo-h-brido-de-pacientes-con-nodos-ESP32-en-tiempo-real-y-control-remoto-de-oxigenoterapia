#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "config.h"
#include "comun.h"
#include "tareas.h"
#include "servo.h"
#include "i2c_bus.h"

static const char *TAG = "MAIN";

/* Aqui VIVEN las colas, buzones, mutex y handles (en comun.h solo se anuncian) */
QueueHandle_t     q_telemetria;
QueueHandle_t     q_comandos;
QueueHandle_t     mb_vitales;
QueueHandle_t     mb_actuador;
QueueHandle_t     mb_ambiente;
SemaphoreHandle_t mtx_i2c;
TaskHandle_t      h_tarea_a = NULL;
TaskHandle_t      h_tarea_b = NULL;
TaskHandle_t      h_tarea_c = NULL;

/* El bus I2C se crea desde el nucleo 1: su interrupcion vive junto a la
   tarea A y ya no la bloquea el DHT22 (que apaga interrupciones en el nucleo 0) */
static void tarea_init_i2c(void *arg)
{
    ESP_ERROR_CHECK(i2c_bus_init());
    ESP_LOGI("MAIN", "bus I2C creado en el nucleo %d", xPortGetCoreID());
    i2c_bus_escanear();
    xTaskNotifyGive((TaskHandle_t)arg);   // avisa a app_main: bus listo
    vTaskDelete(NULL);                    // esta tarea ya no hace falta
}

static void i2c_iniciar_en_nucleo1(void)
{
    xTaskCreatePinnedToCore(tarea_init_i2c, "init_i2c", 4096,
                            xTaskGetCurrentTaskHandle(), 10, NULL, NUCLEO_TIEMPO_REAL);
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);   // espera a que el bus quede listo
}

void app_main(void)
{
    esp_log_level_set("dht", ESP_LOG_NONE);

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

    /* 2) mutex del I2C (con herencia de prioridad) + bus + escaneo */
    mtx_i2c = xSemaphoreCreateMutex();
    i2c_iniciar_en_nucleo1();
    

    /* 3) colas y buzones (antes que las tareas) */
    q_telemetria = xQueueCreate(LARGO_COLA_TEL, sizeof(telemetria_t));
    q_comandos   = xQueueCreate(LARGO_COLA_CMD, sizeof(comando_t));
    mb_vitales   = xQueueCreate(1, sizeof(vitales_t));
    mb_actuador  = xQueueCreate(1, sizeof(estado_valvula_t));
    mb_ambiente  = xQueueCreate(1, sizeof(ambiente_t));
    if (!q_telemetria || !q_comandos || !mb_vitales || !mb_actuador || !mb_ambiente || !mtx_i2c) {
        ESP_LOGE(TAG, "No se pudieron crear las colas/buzones/mutex");
        return;
    }

    /* 4) tareas */
    xTaskCreatePinnedToCore(tarea_supervisor,     "tarea_E",  PILA_TAREA_E,   NULL, PRIO_TAREA_E,   NULL,       NUCLEO_RED);
    xTaskCreatePinnedToCore(tarea_consola_prueba, "consola",  PILA_CONSOLA,   NULL, PRIO_CONSOLA,   NULL,       NUCLEO_RED);
    xTaskCreatePinnedToCore(tarea_comunicaciones, "tarea_C",  PILA_TAREA_C,   NULL, PRIO_TAREA_C,   &h_tarea_c, NUCLEO_RED);
    if (!NODO_EMULADO) xTaskCreatePinnedToCore(tarea_ambiente,       "ambiente", PILA_TAREA_AMB, NULL, PRIO_TAREA_AMB, NULL,       NUCLEO_RED);
    xTaskCreatePinnedToCore(tarea_pantalla,       "tarea_D",  PILA_TAREA_D,   NULL, PRIO_TAREA_D,   NULL,       NUCLEO_TIEMPO_REAL);
    xTaskCreatePinnedToCore(tarea_control,        "tarea_B",  PILA_TAREA_B,   NULL, PRIO_TAREA_B,   &h_tarea_b, NUCLEO_TIEMPO_REAL);
    xTaskCreatePinnedToCore(tarea_muestreo,       "tarea_A",  PILA_TAREA_A,   NULL, PRIO_TAREA_A,   &h_tarea_a, NUCLEO_TIEMPO_REAL);

    ESP_LOGI(TAG, "Teclas: 'a' abrir | 'c' cerrar | 'u' volver a automatico");
}
