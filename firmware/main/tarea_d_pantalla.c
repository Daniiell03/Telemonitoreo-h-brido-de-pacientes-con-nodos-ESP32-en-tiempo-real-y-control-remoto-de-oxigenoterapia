#include <stdio.h>
#include "tareas.h"
#include "comun.h"
#include "config.h"
#include "oled.h"
#include "esp_log.h"
#include "freertos/task.h"

static const char *TAG = "TAREA_D";

void tarea_pantalla(void *arg)
{
    /* PREPARAR: encender la OLED usando el bus (con el microfono) */
    xSemaphoreTake(mtx_i2c, portMAX_DELAY);
    oled_init();
    xSemaphoreGive(mtx_i2c);

    TickType_t ultimo_despertar = xTaskGetTickCount();
    vitales_t v = {0};
    estado_valvula_t est = {0};
    char l[OLED_PAGINAS][22];            // 4 renglones de 21 letras
    uint32_t vueltas = 0;

    while (1) {
        /* ESPERAR */
        vTaskDelayUntil(&ultimo_despertar, pdMS_TO_TICKS(PERIODO_D_MS));
        vueltas++;

        /* LEER (solo mirar los buzones) */
        xQueuePeek(mb_vitales, &v, 0);
        xQueuePeek(mb_actuador, &est, 0);

        /* DECIDIR: llenar las plantillas */
        if (!v.pulso_ok)       snprintf(l[0], sizeof(l[0]), "FC --  SpO2 --.-%% !");
        else if (v.pulso_sim) snprintf(l[0], sizeof(l[0]), "FC %3.0f SpO2 %4.1f%%*", v.fc, v.spo2);
        else                  snprintf(l[0], sizeof(l[0]), "FC %3.0f  SpO2 %4.1f%%", v.fc, v.spo2);
        if (v.amb_ok) {
            snprintf(l[1], sizeof(l[1]), "T %4.1fC  H %3.0f%%", v.temp, v.hum);
        } else {
            snprintf(l[1], sizeof(l[1]), "T --.-C  H --%%");
        }
        snprintf(l[2], sizeof(l[2]), "VALV %s %s",
                 est.comandada_abierta ? "ABIERTA" : "CERRADA",
                 est.modo_auto ? "AUTO" : "MANUAL");
        snprintf(l[3], sizeof(l[3]), "REAL %s  U %2.0f%%",
                 est.real_abierta ? "ABIERTA" : "CERRADA", est.umbral_spo2);

        /* ACTUAR */
        if (oled_presente()) {
            for (int p = 0; p < OLED_PAGINAS; p++) {
                oled_texto(p, l[p]);                       // borrador (sin bus)
            }
            for (int p = 0; p < OLED_PAGINAS; p++) {       // una franja a la vez
                xSemaphoreTake(mtx_i2c, portMAX_DELAY);    //   pedir el microfono
                oled_enviar_pagina(p);                     //   ~3 ms en el bus
                xSemaphoreGive(mtx_i2c);                   //   devolverlo
            }
        } else if (vueltas % 10 == 0) {                    // sin OLED: cada 5 s por el monitor
            ESP_LOGI(TAG, "[pantalla] %s | %s | %s | %s", l[0], l[1], l[2], l[3]);
        }
    }
}
