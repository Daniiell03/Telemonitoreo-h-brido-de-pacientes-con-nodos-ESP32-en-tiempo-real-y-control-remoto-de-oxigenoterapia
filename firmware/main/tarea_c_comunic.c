#include "tareas.h"
#include "comun.h"
#include "esp_log.h"

static const char *TAG = "TAREA_C";

/* Por ahora imprime; el Rol B agrega Wi-Fi + MQTT + buffer offline */
void tarea_comunicaciones(void *arg)
{
    telemetria_t tel;
    estado_valvula_t est;

    while (1) {
        if (xQueueReceive(q_telemetria, &tel, portMAX_DELAY) == pdPASS) {
            bool hay = (xQueuePeek(mb_actuador, &est, 0) == pdPASS);
            ESP_LOGI(TAG, "FC %.0f | SpO2 %.1f | T %.1f | H %.0f | valvula %s (%s)",
                     tel.v.fc, tel.v.spo2, tel.v.temp, tel.v.hum,
                     hay && est.comandada_abierta ? "ABIERTA" : "CERRADA",
                     hay && est.modo_auto ? "auto" : "manual");
        }
    }
}
