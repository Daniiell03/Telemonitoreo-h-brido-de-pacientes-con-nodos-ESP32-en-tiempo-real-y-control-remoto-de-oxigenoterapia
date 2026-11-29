#include <stdio.h>
#include "tareas.h"
#include "comun.h"
#include "freertos/task.h"

/* TEMPORAL: reemplaza al RPC hasta que el Rol B tenga MQTT */
void tarea_consola_prueba(void *arg)
{
    while (1) {
        int tecla = getchar();                 // -1 si no hay tecla
        comando_t cmd;
        bool valida = true;
        if      (tecla == 'a') cmd.tipo = CMD_ABRIR;
        else if (tecla == 'c') cmd.tipo = CMD_CERRAR;
        else if (tecla == 'u') cmd.tipo = CMD_AUTO;
        else valida = false;
        if (valida) xQueueSend(q_comandos, &cmd, 0);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
