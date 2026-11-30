#include "tareas.h"
#include "comun.h"
#include "config.h"
#include "sensor_dht.h"
#include "freertos/task.h"

/* La "ventanilla" del cliente lento: lee el DHT22 sin atrasar a la tarea A */
void tarea_ambiente(void *arg)
{
    TickType_t ultimo_despertar = xTaskGetTickCount();
    ambiente_t amb = { .temp = 0, .hum = 0, .ok = false };

    while (1) {
        vTaskDelayUntil(&ultimo_despertar, pdMS_TO_TICKS(PERIODO_DHT_MS));

        float t, h;
        if (dht_leer(&t, &h)) {
            amb.temp = t;  amb.hum = h;  amb.ok = true;
        } else {
            amb.ok = false;              // se conserva el ultimo valor
        }
        xQueueOverwrite(mb_ambiente, &amb);
    }
}
