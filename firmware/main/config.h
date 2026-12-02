#pragma once
#include "driver/gpio.h"

/* En firmware/main/config.h, cambia la línea de PILA_TAREA_C: */
#define PILA_TAREA_C       6144

/* Y agrega al final de firmware/main/config.h: */
/* ---------- Red, MQTT y Buffer Offline (Tarea C - Rol B) ---------- */
#define CAPACIDAD_RB_OFFLINE    300      // 300 muestras = 5 min a 1 Hz (RF-11)
#define DRENADO_LOTE_MAX        10       // muestras offline reenviadas por ciclo
#define WIFI_MAX_REINTENTOS_AP  3        // intentos antes de alternar a red de respaldo

/* ---------- Pines ---------- */
#define PIN_TP_TAREA_A     GPIO_NUM_23   // punto de prueba (osciloscopio)
#define PIN_SERVO          GPIO_NUM_18   // senal PWM del servo
#define PIN_SWITCH         GPIO_NUM_19   // retroalimentacion de la valvula

/* ---------- Periodos ---------- */
#define PERIODO_A_MS       20            // muestreo
#define PERIODO_B_MS       100           // revision de la tarea de control

/* ---------- Prioridades, nucleos y pilas (diagrama FreeRTOS) ---------- */
#define PRIO_TAREA_A       5
#define PRIO_TAREA_B       4
#define PRIO_TAREA_C       2
#define PRIO_CONSOLA       1
#define NUCLEO_TIEMPO_REAL 1             // tareas A y B
#define NUCLEO_RED         0             // tarea C y consola
#define PILA_TAREA_A       4096
#define PILA_TAREA_B       3072
#define PILA_TAREA_C       4096
#define PILA_CONSOLA       3072

/* ---------- Colas ---------- */
#define LARGO_COLA_TEL     20
#define LARGO_COLA_CMD     5

/* ---------- Servo ---------- */
#define SERVO_US_CERRADA   1000          // 1 ms -> cerrada
#define SERVO_US_ABIERTA   2000          // 2 ms -> abierta
#define SERVO_PERIODO_US   20000         // 50 Hz
#define SERVO_RESOLUCION   16384         // 14 bits

/* ---------- Control de la valvula ---------- */
#define TIEMPO_TRABADA_MS    1000
#define UMBRAL_SPO2_INICIAL  90.0f
#define HISTERESIS_SPO2      2.0f

/* ---------- Tarea E (supervisor) ---------- */
#define PRIO_TAREA_E         1
#define PILA_TAREA_E         3072
#define PERIODO_E_MS         1000
#define REPORTE_E_CADA_S     5          // imprime metricas cada 5 s
#define META_MARGEN_PILA_PCT 25         // RNF-07
#define META_HEAP_MIN_B      40000      // RNF-07

/* ---------- DHT22 (temperatura y humedad ambiente) ---------- */
#define PIN_DHT            GPIO_NUM_4
#define PERIODO_DHT_MS     2000          // el DHT22 solo da 1 lectura cada 2 s

/* ---------- Tarea Ambiente (DHT22): lenta, lejos de la tarea A ---------- */
#define PRIO_TAREA_AMB     3
#define PILA_TAREA_AMB     3072

/* ---------- Bus I2C (MAX30102 + OLED) ---------- */
#define PIN_I2C_SDA        GPIO_NUM_21
#define PIN_I2C_SCL        GPIO_NUM_22
#define I2C_FREQ_HZ        400000        // 400 kHz
#define I2C_TIMEOUT_MS     50
#define I2C_DIR_OLED       0x3C
#define I2C_DIR_MAX30102   0x57

/* ---------- Tarea D (pantalla) ---------- */
#define PRIO_TAREA_D       3
#define PILA_TAREA_D       4096          // snprintf con decimales gasta pila
#define PERIODO_D_MS       500

/* ---------- MAX30102 y algoritmo de pulso ---------- */
#define PULSO_MS_MUESTRA   10            // 100 muestras por segundo
#define UMBRAL_DEDO_IR     50000         // por debajo: no hay dedo
#define PULSO_MIN_MS       300           // 200 lpm maximo
#define PULSO_MAX_MS       1500          // 40 lpm minimo

/* ---------- Tipo de nodo ---------- */
#define NODO_EMULADO       1            // 0 = nodo 1 (sensores reales) | 1 = nodo 2 (generador + potenciometros)

/* ---------- ADC1 del nodo emulado ---------- */
#define ADC_CANAL_PULSO    ADC_CHANNEL_6 // GPIO34: generador de senal
#define ADC_CANAL_SPO2     ADC_CHANNEL_7 // GPIO35: potenciometro de SpO2
#define ADC_CANAL_TEMP     ADC_CHANNEL_0 // GPIO36: potenciometro de temperatura
#define ADC_MV_MAX         2450          // rango util con atenuacion de 12 dB

/* Retardo de control: la SpO2 debe sostenerse este tiempo antes de mover la valvula */
#define RETARDO_CONTROL_MS 3000
