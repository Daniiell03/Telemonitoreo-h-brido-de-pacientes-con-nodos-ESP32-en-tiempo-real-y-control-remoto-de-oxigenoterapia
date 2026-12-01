#include <stdio.h>
#include "tareas.h"
#include "comun.h"
#include "esp_log.h"

static const char *TAG = "TAREA_C";

/* Por ahora imprime; el Rol B agrega Wi-Fi + MQTT + buffer offline */
void tarea_comunicaciones(void *arg)
{
    telemetria_t tel;
    estado_valvula_t est;
    char pulso[40], amb[32];

    while (1) {
        if (xQueueReceive(q_telemetria, &tel, portMAX_DELAY) == pdPASS) {
            bool hay = (xQueuePeek(mb_actuador, &est, 0) == pdPASS);

            if (tel.v.pulso_ok) {
                snprintf(pulso, sizeof(pulso), "FC %.0f | SpO2 %.1f%s",
                         tel.v.fc, tel.v.spo2, tel.v.pulso_sim ? " [sim]" : "");
            } else {
                snprintf(pulso, sizeof(pulso), "FC -- | SpO2 -- (sin pulso valido)");
            }
            if (tel.v.amb_ok) {
                snprintf(amb, sizeof(amb), "T %.1f | H %.0f", tel.v.temp, tel.v.hum);
            } else {
                snprintf(amb, sizeof(amb), "T -- | H --");
            }

            ESP_LOGI(TAG, "%s | %s | valvula %s (%s)", pulso, amb,
                     (hay && est.comandada_abierta) ? "ABIERTA" : "CERRADA",
                     (hay && est.modo_auto) ? "auto" : "manual");
        }
    }
}
