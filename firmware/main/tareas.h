#pragma once
/* Menu de tareas: las crea app_main (ver prioridades en config.h) */
void tarea_muestreo(void *arg);        // A: muestreo, 20 ms
void tarea_control(void *arg);         // B: control de la valvula
void tarea_comunicaciones(void *arg);  // C: comunicaciones (Rol B)
void tarea_consola_prueba(void *arg);  // TEMPORAL: comandos por teclado
void tarea_supervisor(void *arg);              // E: supervisor
#include <stdint.h>
uint32_t tarea_a_periodos_perdidos(void);      // metrica de la tarea A
void tarea_ambiente(void *arg);                // lee el DHT22 cada 2 s
void tarea_pantalla(void *arg);                // D: interfaz local (OLED)
