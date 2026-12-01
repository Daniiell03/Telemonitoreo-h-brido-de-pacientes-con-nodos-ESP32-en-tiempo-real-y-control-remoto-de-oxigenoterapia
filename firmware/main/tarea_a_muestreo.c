#include "tareas.h"
#include "comun.h"
#include "config.h"
#include "sensor_max30102.h"
#include "pulso.h"
#include "emulado.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "freertos/task.h"
#include "driver/gpio.h"

#define CICLOS_POR_SEGUNDO  (1000 / PERIODO_A_MS)            // 50
#define MAX_MUESTRAS        8

static const char *TAG = "TAREA_A";
static uint32_t periodos_perdidos = 0;

uint32_t tarea_a_periodos_perdidos(void)
{
    return periodos_perdidos;
}

/* SIMULADO: solo si el nodo es real y el MAX30102 no responde */
static void fc_spo2_simulados(uint32_t ciclos, float *fc, float *spo2)
{
    float t = (ciclos / CICLOS_POR_SEGUNDO) % 60;
    *spo2 = (t < 30) ? 97.0f - 11.0f * t / 30.0f
                     : 86.0f + 11.0f * (t - 30) / 30.0f;
    *fc = 75.0f + (97.0f - *spo2);
}

void tarea_muestreo(void *arg)
{
    /* PREPARAR: segun el tipo de nodo */
    bool usar_sensor = false;
    if (NODO_EMULADO) {
        emulado_init();
    } else {
        xSemaphoreTake(mtx_i2c, portMAX_DELAY);
        max30102_init();
        xSemaphoreGive(mtx_i2c);
        usar_sensor = max30102_presente();
    }

    TickType_t ultimo_despertar = xTaskGetTickCount();
    uint32_t ciclos = 0;
    int nivel = 0;
    ambiente_t amb = { .temp = 0, .hum = 0, .ok = false };
    uint32_t rojo[MAX_MUESTRAS], ir[MAX_MUESTRAS];

    esp_task_wdt_add(NULL);

    while (1) {
        esp_task_wdt_reset();
        nivel = !nivel;
        gpio_set_level(PIN_TP_TAREA_A, nivel);
        ciclos++;

        /* cada 20 ms: recoger muestras de pulso */
        if (NODO_EMULADO) {
            emulado_muestrear_pulso();                      // ADC, sin bus I2C
        } else if (usar_sensor) {
            xSemaphoreTake(mtx_i2c, portMAX_DELAY);
            int n = max30102_leer_fifo(rojo, ir, MAX_MUESTRAS);
            xSemaphoreGive(mtx_i2c);
            for (int i = 0; i < n; i++) pulso_agregar(rojo[i], ir[i]);
        }

        /* cada 1 s: armar los vitales */
        if (ciclos % CICLOS_POR_SEGUNDO == 0) {
            vitales_t v = { .tiempo_us = esp_timer_get_time() };

            if (NODO_EMULADO) {
                v.pulso_ok  = emulado_resultado(&v.fc, &v.spo2, &v.temp);
                v.pulso_sim = false;
                v.hum = 0;  v.amb_ok = true;                // temperatura del potenciometro
            } else {
                xQueuePeek(mb_ambiente, &amb, 0);
                v.temp = amb.temp;  v.hum = amb.hum;  v.amb_ok = amb.ok;
                if (usar_sensor) {
                    v.pulso_sim = false;
                    v.pulso_ok  = pulso_resultado(&v.fc, &v.spo2);
                    if (!v.pulso_ok) { v.fc = 0; v.spo2 = 0; }
                } else {
                    fc_spo2_simulados(ciclos, &v.fc, &v.spo2);
                    v.pulso_ok = true;  v.pulso_sim = true;
                }
            }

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
