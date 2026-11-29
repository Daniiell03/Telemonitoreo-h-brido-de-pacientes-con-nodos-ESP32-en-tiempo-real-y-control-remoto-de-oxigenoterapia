#include "tareas.h"
#include "comun.h"
#include "config.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/task.h"

static const char *TAG = "TAREA_E";

/* (2) porcentaje de la pila que nunca se ha usado */
static unsigned margen_pila_pct(TaskHandle_t h, uint32_t pila_bytes)
{
    if (h == NULL) return 0;
    return (unsigned) (uxTaskGetStackHighWaterMark(h) * 100 / pila_bytes);
}

void tarea_supervisor(void *arg)
{
    TickType_t ultimo_despertar = xTaskGetTickCount();
    uint32_t segundos = 0;

    while (1) {
        vTaskDelayUntil(&ultimo_despertar, pdMS_TO_TICKS(PERIODO_E_MS));
        segundos++;
        if (segundos % REPORTE_E_CADA_S != 0) continue;   // reporta cada 5 s

        unsigned pa = margen_pila_pct(h_tarea_a, PILA_TAREA_A);
        unsigned pb = margen_pila_pct(h_tarea_b, PILA_TAREA_B);
        unsigned pc = margen_pila_pct(h_tarea_c, PILA_TAREA_C);
        uint32_t heap     = esp_get_free_heap_size();           // (3)
        uint32_t heap_min = esp_get_minimum_free_heap_size();

        ESP_LOGI(TAG, "heap %lu B (min %lu B) | pila libre A %u%% B %u%% C %u%% | perdidos A: %lu",
                 (unsigned long) heap, (unsigned long) heap_min, pa, pb, pc,
                 (unsigned long) tarea_a_periodos_perdidos());

        if (pa < META_MARGEN_PILA_PCT || pb < META_MARGEN_PILA_PCT || pc < META_MARGEN_PILA_PCT) {
            ESP_LOGW(TAG, "margen de pila por debajo de %d %%", META_MARGEN_PILA_PCT);
        }
        if (heap_min < META_HEAP_MIN_B) {
            ESP_LOGW(TAG, "memoria minima por debajo de %d B", META_HEAP_MIN_B);
        }
    }
}
