#include <stdio.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"

static const char *TAG = "MAIN";

#define PIN_TP_TAREA_A   GPIO_NUM_23   // punto de prueba para el osciloscopio
#define PERIODO_A_MS     20            // periodo de la tarea A

/* Tarea A: muestreo (por ahora sin sensores) */
static void tarea_muestreo(void *arg)
{
    TickType_t ultimo_despertar = xTaskGetTickCount();
    uint32_t ciclos = 0;
    int nivel = 0;

    while (1) {
        nivel = !nivel;                          // invierte 0 <-> 1
        gpio_set_level(PIN_TP_TAREA_A, nivel);   // se ve en el osciloscopio

        ciclos++;
        if (ciclos % 50 == 0) {                  // 50 ciclos x 20 ms = 1 s
            ESP_LOGI("TAREA_A", "ciclo %lu | nucleo %d | tick %lu",
                     (unsigned long) ciclos,
                     xPortGetCoreID(),
                     (unsigned long) xTaskGetTickCount());
        }

        vTaskDelayUntil(&ultimo_despertar, pdMS_TO_TICKS(PERIODO_A_MS));
    }
}

void app_main(void)
{
    gpio_reset_pin(PIN_TP_TAREA_A);
    gpio_set_direction(PIN_TP_TAREA_A, GPIO_MODE_OUTPUT);

    xTaskCreatePinnedToCore(tarea_muestreo, "tarea_A", 4096, NULL, 5, NULL, 1);

    ESP_LOGI(TAG, "Tarea A creada. app_main termina.");
}
