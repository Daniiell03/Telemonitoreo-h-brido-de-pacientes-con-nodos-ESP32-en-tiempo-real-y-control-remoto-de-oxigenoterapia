# Documentación Técnica y Validación Experimental — Rol B: Conectividad, Nube y Nodo Emulado

**Instituto Tecnológico de Costa Rica — Escuela de Ingeniería Electrónica**  
**Curso:** Taller de Sistemas Embebidos · II Semestre 2026  
**Proyecto III:** *Telemonitoreo híbrido de pacientes con nodos ESP32 en tiempo real y control remoto de oxigenoterapia*  
**Responsable del Documento:** Saúl Quesada (**Rol B — Conectividad y Nube**)  
**Integración con:** Daniel Chavarría (**Rol A — Edge y FreeRTOS**)  
**Fecha:** 02 de diciembre de 2026

---

## 1. Resumen Ejecutivo del Rol B

Este documento detalla la implementación, integración y validación experimental correspondientes al **Rol B (Conectividad y Nube)** dentro de la arquitectura *Edge-to-Cloud* de telemonitoreo de pacientes. El alcance desarrollado comprende tres pilares:

1. **Firmware de Conectividad en Tiempo Real (`Tarea C` en Núcleo 0, ESP-IDF v5.5.6):**
   - Gestión de red Wi-Fi en modo estación (`WIFI_MODE_STA`) con conmutación automática a red de respaldo y reconexión 100 % asíncrona basada en eventos (`esp_event` y `EventGroupHandle_t eg_red`), sin bucles bloqueantes (`while(!connected)`).
   - Sincronización horaria mediante **SNTP** (`pool.ntp.org`) para estampar cada muestra con marca de tiempo Unix en milisegundos (`ts`).
   - Cliente **MQTT** (`esp_mqtt_client`, QoS 1) conectado a **ThingsBoard Cloud** (`mqtt://mqtt.thingsboard.cloud:1883`), con publicación de signos vitales a $1\text{ Hz}$ (**RF-04**), publicación de métricas de salud del supervisor cada $5\text{ s}$ (**RF-12**) y suscripción a comandos **RPC bidireccionales** (`setValvula`, `setUmbralSpO2`, `getValvula`, `getUmbralSpO2`) con latencia inferior a $1\text{ s}$ (**RF-05, RF-06, RNF-02**).
   - **Buffer circular offline en RAM estática (`rb_offline`)** con capacidad para **300 muestras** ($5\text{ min}$ a $1\text{ Hz}$, **RF-11**), que almacena la telemetría durante cortes de red y la drena en lotes ordenados al reconectar sin afectar el determinismo de la Tarea A en el Núcleo 1 (**RNF-04**) ni violar el presupuesto de memoria (**RNF-07**).
2. **Plataforma Cloud en ThingsBoard (`thingsboard/`):**
   - Aprovisionamiento de dispositivos, cadena de reglas (`rule_chain_telemonitoreo.json`) para la detección y despeje automático de 4 niveles de alarma clínica (**RF-09**) y panel de control (`dashboard_telemonitoreo.json`) para el personal de salud.
3. **Implementación y Validación del Nodo 2 (Paciente Emulado):**
   - Montaje físico sobre placa **Wemos D1 R32 (ESP32-WROOM-32)** utilizando los canales del **ADC1** (`GPIO34`, `GPIO35`, `GPIO36`), generador de funciones de laboratorio ($0.8\text{–}2.2\text{ Hz}$), potenciómetros con limitación de rango a $2.48\text{ V}$, servomotor PWM (`GPIO18`) y switch de retroalimentación de final de carrera (`GPIO19`).

---

## 2. Arquitectura de Software de Conectividad (Tarea C — Núcleo 0)

### 2.1. Aislamiento de Núcleos y Prioridades en FreeRTOS
En el SoC ESP32 (doble núcleo Xtensa LX6 a $240\text{ MHz}$), las tareas internas de la pila Wi-Fi (`wifi`, prioridad 23) y TCP/IP (`tiT` / lwIP, prioridad 18) se ejecutan en el **Núcleo 0 (`PRO_CPU`)**. Para garantizar que las ráfagas de red y los procesos de reconexión jamás interfieran con el muestreo determinista de $20\text{ ms}$ (**RNF-01, RNF-04**):
- Las tareas críticas de tiempo real (**Tarea A — Muestreo**, prio 5; **Tarea B — Control**, prio 4; **Tarea D — Pantalla**, prio 3) están fijadas al **Núcleo 1 (`APP_CPU`)**.
- La **Tarea C (`tarea_comunicaciones`)** y la **Tarea E (`tarea_supervisor`)** están fijadas al **Núcleo 0 (`NUCLEO_RED`)** con prioridades 2 y 1 respectivamente, y una pila asignada a la Tarea C de **`6144 Bytes`** (`PILA_TAREA_C`).

### 2.2. Comunicación Entre Tareas sin Variables Globales (RNF-06)
La Tarea C interactúa con el resto del firmware exclusivamente a través de primitivas thread-safe de FreeRTOS declaradas en `comun.h`:
- **`q_telemetria` (Cola `A → C`, longitud 20 × `telemetria_t`):** La Tarea A deposita 1 muestra por segundo con `xQueueSend(..., 0)` (sin bloqueo). La Tarea C extrae las muestras con `xQueueReceive(..., pdMS_TO_TICKS(500))`.
- **`mb_actuador` (Buzón `B → C`, longitud 1 × `estado_valvula_t`):** La Tarea C lee mediante `xQueuePeek(..., 0)` el estado comandado de la válvula (`comandada_abierta`), la confirmación física del final de carrera (`real_abierta`), el modo de operación (`modo_auto`) y el umbral vigente (`umbral_spo2`).
- **`q_comandos` (Cola `C → B`, longitud 5 × `comando_t`):** Cuando llega un comando RPC por MQTT (`setValvula` o `setUmbralSpO2`), el callback de eventos de MQTT empaqueta una estructura `comando_t` (`CMD_ABRIR`, `CMD_CERRAR`, `CMD_AUTO` o `CMD_UMBRAL` con su `float valor`) y la envía sin bloqueo a `q_comandos`, despertando de inmediato a la Tarea B.
- **`eg_red` (Event Group de Red):** Gestiona los bits `BIT_WIFI_OK` (`1 << 0`) y `BIT_MQTT_OK` (`1 << 1`) activados/limpiados asíncronamente por los manejadores `wifi_event_handler` y `mqtt_event_handler`.

### 2.3. Gestión Asíncrona de Wi-Fi, Red de Respaldo y Watchdog (RNF-03, RNF-10)
1. **Seguridad de credenciales (RNF-10):** Las credenciales `WIFI_SSID_1/2`, `WIFI_PASS_1/2`, `TB_TOKEN` y `TB_URI` se leen desde `firmware/main/credenciales.h`, archivo excluido del control de versiones en `.gitignore` (se provee `credenciales.ejemplo.h` como plantilla).
2. **Conmutación automática de AP:** Si el enlace Wi-Fi se pierde (`WIFI_EVENT_STA_DISCONNECTED`), el manejador limpia `BIT_WIFI_OK | BIT_MQTT_OK` e invoca `esp_wifi_connect()` de forma no bloqueante. Tras `WIFI_MAX_REINTENTOS_AP = 3` intentos fallidos consecutivos, el sistema alterna automáticamente entre la red principal y el hotspot de respaldo.
3. **Baja latencia de recepción:** Se desactiva el ahorro de energía del módem mediante `esp_wifi_set_ps(WIFI_PS_NONE)`, reduciendo el tiempo de respuesta a paquetes MQTT entrantes (RPC) por debajo de $50\text{ ms}$.
4. **Supervisión por Task Watchdog Timer (TWDT):** La Tarea C se suscribe al watchdog de 5 segundos (`esp_task_wdt_add(NULL)`) y lo alimenta (`esp_task_wdt_reset()`) en cada iteración y durante el drenado del buffer offline, evitando el uso de `portMAX_DELAY`.

### 2.4. Diseño del Buffer Circular Estático `rb_offline` (RF-11, RNF-07)
Para evitar la fragmentación del heap y cumplir con **RNF-07** ($\text{heap libre} > 40\text{ kB}$), el buffer offline se implementó en memoria estática (`.bss`) con capacidad exacta para `CAPACIDAD_RB_OFFLINE = 300` muestras ($5\text{ minutos}$ a $1\text{ Hz}$):

```c
typedef struct {
    int64_t ts_ms;          // Marca de tiempo Unix en ms (SNTP)
    float   fc;             // Frecuencia cardiaca (lpm)
    float   spo2;           // Saturacion de oxigeno (%)
    float   temp;           // Temperatura (C)
    uint8_t valvula      : 1;
    uint8_t valvula_fb   : 1;
    uint8_t modo_auto    : 1;
    uint8_t pulso_ok     : 1;
    uint8_t umbral_spo2;
} muestra_offline_t;

static muestra_offline_t rb_offline[CAPACIDAD_RB_OFFLINE]; // 300 x 24 B = 7.2 kB en .bss