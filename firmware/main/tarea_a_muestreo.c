#include "tareas.h"
#include "comun.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "freertos/task.h"
#include "driver/gpio.h"

#define CICLOS_POR_SEGUNDO  (1000 / PERIODO_A_MS)            // 50

static const char *TAG = "TAREA_A";
static uint32_t periodos_perdidos = 0;

uint32_t tarea_a_periodos_perdidos(void)
{
    return periodos_perdidos;
}

/* SIMULADO: solo FC y SpO2, hasta que llegue el MAX30102 */
static void fc_spo2_simulados(uint32_t ciclos, float *fc, float *spo2)
{
    float t = (ciclos / CICLOS_POR_SEGUNDO) % 60;
    *spo2 = (t < 30) ? 97.0f - 11.0f * t / 30.0f
                     : 86.0f + 11.0f * (t - 30) / 30.0f;
    *fc = 75.0f + (97.0f - *spo2);
}

void tarea_muestreo(void *arg)
{
    TickType_t ultimo_despertar = xTaskGetTickCount();
    uint32_t ciclos = 0;
    int nivel = 0;
    ambiente_t amb = { .temp = 0, .hum = 0, .ok = false };

    esp_task_wdt_add(NULL);

    while (1) {
        esp_task_wdt_reset();
        nivel = !nivel;
        gpio_set_level(PIN_TP_TAREA_A, nivel);
        ciclos++;

        if (ciclos % CICLOS_POR_SEGUNDO == 0) {
            xQueuePeek(mb_ambiente, &amb, 0);        // solo MIRA: microsegundos

            vitales_t v = { .temp = amb.temp, .hum = amb.hum, .amb_ok = amb.ok,
                            .tiempo_us = esp_timer_get_time() };
            fc_spo2_simulados(ciclos, &v.fc, &v.spo2);

            xQueueOverwrite(mb_vitales, &v);
            telemetria_t tel = { .ciclo = ciclos, .v = v };
            if (xQueueSend(q_telemetria, &tel, 0) != pdPASS) {
                ESP_LOGW(TAG, "cola llena: muestra descartada");
            }
        }

        if (xTaskDelayUntil(&ultimo_despertar, pdMS_TO_TICKS(PERIODO_A_MS)) == pdFALSE) {
            periodos_perdidos++;
        }
    }
}
