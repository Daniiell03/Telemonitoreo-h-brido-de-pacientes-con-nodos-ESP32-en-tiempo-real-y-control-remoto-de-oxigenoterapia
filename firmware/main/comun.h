#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

/* ---------- Fichas que viajan entre tareas ---------- */
typedef struct { float fc, spo2, temp, hum; bool amb_ok, pulso_ok, pulso_sim; int64_t tiempo_us; } vitales_t;
typedef struct { uint32_t ciclo; vitales_t v; } telemetria_t;

typedef enum { CMD_ABRIR, CMD_CERRAR, CMD_AUTO, CMD_UMBRAL } tipo_comando_t;
typedef struct {
    tipo_comando_t tipo;
    float          valor;   // usado cuando tipo == CMD_UMBRAL (80.0 a 100.0 %)
} comando_t;

typedef struct {
    bool  comandada_abierta, real_abierta, modo_auto;
    float umbral_spo2;
} estado_valvula_t;

/* ---------- Colas y buzones compartidos ---------- */
/* "extern" = la variable existe, pero vive en telemonitoreo.c */
extern QueueHandle_t q_telemetria;   // cola   A -> C
extern QueueHandle_t q_comandos;     // cola   C -> B
extern QueueHandle_t mb_vitales;     // buzon  A -> B, D
extern QueueHandle_t mb_actuador;    // buzon  B -> C, D

/* ---------- Handles ("control remoto") de las tareas ---------- */
#include "freertos/task.h"
extern TaskHandle_t h_tarea_a;
extern TaskHandle_t h_tarea_b;
extern TaskHandle_t h_tarea_c;

/* ---------- Ambiente (DHT22) ---------- */
typedef struct { float temp, hum; bool ok; } ambiente_t;
extern QueueHandle_t mb_ambiente;    // buzon  Ambiente -> A

/* ---------- Mutex del bus I2C (el "microfono") ---------- */
#include "freertos/semphr.h"
extern SemaphoreHandle_t mtx_i2c;