#include "tareas.h"
#include "comun.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include "driver/gpio.h"

#define CICLOS_POR_SEGUNDO  (1000 / PERIODO_A_MS)   // 1000 ms / 20 ms = 50

static const char *TAG = "TAREA_A";

/* SIMULADO (privada): se reemplaza por los sensores reales */
static vitales_t vitales_simulados(uint32_t ciclos)
{
    float t = (ciclos / CICLOS_POR_SEGUNDO) % 60;   // segundo dentro de 60 s
    float spo2 = (t < 30) ? 97.0f - 11.0f * t / 30.0f
                          : 86.0f + 11.0f * (t - 30) / 30.0f;
    vitales_t v = {
        .fc = 75.0f + (97.0f - spo2),
        .spo2 = spo2, .temp = 25.0f, .hum = 60.0f,
        .tiempo_us = esp_timer_get_time()
    };
    return v;
}

void tarea_muestreo(void *arg)
{
    TickType_t ultimo_despertar = xTaskGetTickCount();
    uint32_t ciclos = 0;
    int nivel = 0;

    while (1) {
        nivel = !nivel;
        gpio_set_level(PIN_TP_TAREA_A, nivel);       // osciloscopio
        ciclos++;

        if (ciclos % CICLOS_POR_SEGUNDO == 0) {      // 1 vez por segundo
            vitales_t v = vitales_simulados(ciclos);
            xQueueOverwrite(mb_vitales, &v);
            telemetria_t tel = { .ciclo = ciclos, .v = v };
            if (xQueueSend(q_telemetria, &tel, 0) != pdPASS) {
                ESP_LOGW(TAG, "cola llena: muestra descartada");
            }
        }
        vTaskDelayUntil(&ultimo_despertar, pdMS_TO_TICKS(PERIODO_A_MS));
    }
}
