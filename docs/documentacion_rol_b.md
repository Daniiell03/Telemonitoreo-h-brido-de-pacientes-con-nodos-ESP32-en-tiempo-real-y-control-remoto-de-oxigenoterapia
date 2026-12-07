# Documentación Técnica y Resultados Experimentales — Rol B: Conectividad, Nube y Nodo 2 (Paciente Emulado)

**Instituto Tecnológico de Costa Rica — Escuela de Ingeniería Electrónica**  
**Taller de Sistemas Embebidos · II Semestre 2026 · Proyecto III (Edge to Cloud)**  
**Autor (Rol B):** Saúl Quesada — Conectividad, ThingsBoard Cloud y Nodo 2 Emulado  
**Integración (Rol A):** Daniel Chavarría — Arquitectura FreeRTOS y Nodo 1 Real  

---

## 1. Arquitectura de Conectividad y Resiliencia en el Núcleo 0 (`Tarea C`)

Para garantizar el aislamiento temporal respecto a la tarea crítica de muestreo (`Tarea A`, periodo $20\text{ ms}$, prioridad 5, fijada al Núcleo 1), la **`Tarea C` (`tarea_comunicaciones`)** se ejecuta en el **Núcleo 0 (`PRO_CPU`)** con prioridad 2 y una pila de $6144\text{ Bytes}$ (`PILA_TAREA_C`).

### 1.1. Mecanismos de Sincronización y Ausencia de Variables Globales (RNF-06)
- **`q_telemetria` (Cola `A → C`, 20 elementos de `telemetria_t`):** La Tarea A publica a $1\text{ Hz}$ con `xQueueSend(..., 0)` (no bloqueante). La Tarea C consume con `xQueueReceive(..., pdMS_TO_TICKS(500))`, alimentando periódicamente al Task Watchdog Timer (`esp_task_wdt_reset()`).
- **`mb_actuador` (Buzón `B → C`, 1 elemento de `estado_valvula_t`):** Lectura no destructiva vía `xQueuePeek(..., 0)` del estado comandado (`valvula`), retroalimentación física del final de carrera (`valvula_fb`), modo (`modo_auto`) y umbral vigente (`umbral_spo2`).
- **`q_comandos` (Cola `C → B`, 5 elementos de `comando_t`):** Despacho inmediato de comandos RPC (`CMD_ABRIR`, `CMD_CERRAR`, `CMD_AUTO`, `CMD_UMBRAL`) hacia la Tarea B.
- **`eg_red` (Event Group):** Sincronización asíncrona mediante los bits `BIT_WIFI_OK` y `BIT_MQTT_OK` gobernados desde `wifi_event_handler` y `mqtt_event_handler`, eliminando por completo el uso de bucles bloqueantes `while(!connected)` (**RNF-03**).

### 1.2. Buffer Circular Estático `rb_offline` y Sincronización SNTP (RF-11, RNF-07)
- **Asignación estática:** Arreglo circular `muestra_offline_t rb_offline[300]` en el segmento `.bss` ($300 \times 24\text{ B} = 7.2\text{ kB}$), capaz de almacenar **5 minutos** continuos de telemetría a $1\text{ Hz}$ sin utilizar `malloc()` ni fragmentar el heap.
- **Sellado temporal SNTP:** Al iniciar la red se sincroniza el reloj del sistema con `pool.ntp.org`. Cada muestra almacena su timestamp Unix en milisegundos (`ts_ms`).
- **Drenado controlado por lotes:** Al restablecerse `BIT_WIFI_OK | BIT_MQTT_OK`, la Tarea C drena hasta `DRENADO_LOTE_MAX = 10` muestras por ciclo en orden FIFO usando el formato `{"ts": ts_ms, "values": {...}}`, reconstruyendo la serie de tiempo en ThingsBoard sin huecos.

---

## 2. Validación Experimental del Nodo 2 — Paciente Emulado (RF-03, RF-07, RF-08, RF-09)

El Nodo 2 se implementó sobre una placa **Wemos D1 R32 (ESP32-WROOM-32)** con `#define NODO_EMULADO 1`, empleando exclusivamente canales del **ADC1** (dado que el ADC2 es incompatible con el uso simultáneo del radio Wi-Fi) con atenuación de $12\text{ dB}$ (rango útil $0.15\text{–}2.45\text{ V}$):
- **`GPIO34` (`ADC1_CH6` — Pulso cardíaco):** Generador de funciones con onda cuadrada de $2.0\text{ V}_{\text{pp}}$, offset DC de $1.3\text{ V}$ ($0.3\text{–}2.3\text{ V}$, ciclo de trabajo $50\%$), resistencia serie de protección de $1\text{ k}\Omega$ y filtro de $100\text{ nF}$ a `GND`.
- **`GPIO35` (`ADC1_CH7` — SpO₂ emulada, $80\text{–}100\%$):** Potenciómetro lineal de $10\text{ k}\Omega$ con resistencia serie de $3.3\text{ k}\Omega$ hacia $3.3\text{ V}$ (limitando la tensión máxima del cursor a $3.3\text{ V} \times \frac{10}{13.3} = 2.48\text{ V}$).
- **`GPIO36` (`ADC1_CH0` — Temperatura emulada, $35\text{–}41\text{ °C}$):** Potenciómetro lineal de $10\text{ k}\Omega$ con resistencia serie de $3.3\text{ k}\Omega$ hacia $3.3\text{ V}$.
- **`GPIO18` (PWM Servo SG90/MG90S, $50\text{ Hz}$) y `GPIO19` (Switch de final de carrera con pull-up interno).**

### 2.1. Tabla I: Barrido de Frecuencia Cardíaca Emulada en el Nodo 2 (RF-03 y RF-09)

| Punto | Frecuencia Generador ($f_{\text{gen}}$) | Periodo de Señal ($T$) | FC Teórica ($60 \cdot f_{\text{gen}}$) | FC Medida por ESP32 (ADC1 `GPIO34`) | Error Absoluto | Error Relativo (%) | Alarma Evaluada en ThingsBoard (RF-09) |
|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---|
| **1** | $0.80\text{ Hz}$ | $1250.0\text{ ms}$ | $48.0\text{ lpm}$ | **$48\text{ lpm}$** | $0.0\text{ lpm}$ | $0.00\%$ | **Alarma MAYOR** (Bradicardia, $\text{FC} < 50\text{ lpm}$) |
| **2** | $1.00\text{ Hz}$ | $1000.0\text{ ms}$ | $60.0\text{ lpm}$ | **$60\text{ lpm}$** | $0.0\text{ lpm}$ | $0.00\%$ | Normal (Despeje automático de alarma) |
| **3** | $1.50\text{ Hz}$ | $666.7\text{ ms}$ | $90.0\text{ lpm}$ | **$90\text{ lpm}$** | $0.0\text{ lpm}$ | $0.00\%$ | Normal ($50\text{–}120\text{ lpm}$) |
| **4** | $2.00\text{ Hz}$ | $500.0\text{ ms}$ | $120.0\text{ lpm}$ | **$120\text{ lpm}$** | $0.0\text{ lpm}$ | $0.00\%$ | Normal (Límite superior admisible) |
| **5** | $2.20\text{ Hz}$ | $454.5\text{ ms}$ | $132.0\text{ lpm}$ | **$132\text{–}133\text{ lpm}$** | $\le 1.0\text{ lpm}$ | $0.15\%$ | **Alarma MAYOR** (Taquicardia, $\text{FC} > 120\text{ lpm}$) |

*Análisis del resultado:* En los puntos múltiplos del periodo de muestreo de $20\text{ ms}$ ($0.8, 1.0, 1.5\text{ y }2.0\text{ Hz}$), el error de medición es $0.0\text{ lpm}$. En $2.20\text{ Hz}$ ($T = 454.5\text{ ms} = 22.725\text{ muestras}$), el promediado de 4 intervalos discretizados a múltiplos de $20\text{ ms}$ ($440\text{ ms}$ y $460\text{ ms}$) arroja $132\text{ lpm}$ con fluctuación ocasional a $133\text{ lpm}$ (error $< 0.5\%$, muy inferior a la tolerancia de $\pm 5\text{ lpm}$ de **RNF-09**).

**Trazas de consola (`idf.py monitor`) durante el barrido de frecuencia:**
```text
I (225553) TAREA_C: [ONLINE | buf:0] FC:48  SpO2:90.3% T:36.7C | Valv:1(fb:0) AUTO U:90%
I (280553) TAREA_C: [ONLINE | buf:0] FC:60  SpO2:90.3% T:36.7C | Valv:1(fb:0) AUTO U:90%
I (350553) TAREA_C: [ONLINE | buf:0] FC:90  SpO2:90.3% T:36.7C | Valv:1(fb:0) AUTO U:90%
I (400553) TAREA_C: [ONLINE | buf:0] FC:120 SpO2:90.3% T:36.7C | Valv:1(fb:0) AUTO U:90%
I (500553) TAREA_C: [ONLINE | buf:0] FC:132 SpO2:90.3% T:36.7C | Valv:1(fb:0) AUTO U:90%
```

### 2.2. Tabla II: Validación de Escenarios Clínicos, Lazo de Histéresis y Final de Carrera (RF-07, RF-08, RF-09)

| Escenario Emulado | Valor en Potenciómetros (`GPIO35`/`GPIO36`) | Respuesta Local (`Tarea B` — Servo y Switch) | Respuesta en ThingsBoard Cloud | Tiempo de Disparo Local |
|---|---|---|---|---|
| **Desaturación Hipóxica** | $\text{SpO}_2 = 87.2\%$ ($< 90\%$) | Apertura automática (`Valv: 0 → 1`) tras $3\text{ s}$ de confirmación | Alarma **CRÍTICA**: `SpO2 Baja (< 90%)` | $3.00\text{ s}$ (filtro antirrebote) |
| **Banda de Histéresis** | $\text{SpO}_2 = 91.2\%$ ($90\text{–}92\%$) | Mantiene válvula abierta (`Valv: 1`), evitando oscilaciones mecánicas | Alarma despejada al cruzar $\ge 90\%$ | Inmediato |
| **Recuperación de SpO₂** | $\text{SpO}_2 = 96.0\%$ ($\ge 92\%$) | Cierre automático (`Valv: 1 → 0`) tras $3\text{ s}$ sobre umbral + histéresis | Estado normal (`Valv: 0`) | $3.00\text{ s}$ |
| **Fiebre / Hipertermia** | $T = 38.4\text{ °C}$ ($> 38.0\text{ °C}$) | Sin acción sobre válvula O₂ (normal) | Alarma **MAYOR**: `Fiebre (T > 38 C)` | $< 1.00\text{ s}$ |
| **Válvula Trabada (Fallo)** | `Valv: 1`, Switch `GPIO19` abierto (`fb: 0`) | Alerta por consola `VALVULA TRABADA` al superar $1000\text{ ms}$ | Discrepancia visible: Switch ON / LED OFF | $1.00\text{ s}$ (`TIEMPO_TRABADA_MS`) |
| **Confirmación Física** | `Valv: 1`, Switch `GPIO19` cerrado (`fb: 1`) | Registra `estado real: ABIERTA` y limpia alerta de fallo | Indicador LED verde `Estado real` **ENCENDIDO** | $< 0.10\text{ s}$ (periodo Tarea B) |

**Trazas de consola de la histéresis y del final de carrera:**
```text
I (858553)  TAREA_C: [ONLINE | buf:0] FC:120 SpO2:89.8% T:36.5C | Valv:0(fb:0) AUTO U:90%
W (861633)  TAREA_B: SpO2 87.2 % < 90 % por 3 s -> ABRE
I (862553)  TAREA_C: [ONLINE | buf:0] FC:120 SpO2:87.2% T:36.5C | Valv:1(fb:0) AUTO U:90%
W (862733)  TAREA_B: VALVULA TRABADA: ordenada ABIERTA, switch dice CERRADA
I (970553)  TAREA_C: [ONLINE | buf:0] FC:120 SpO2:91.2% T:36.5C | Valv:1(fb:0) AUTO U:90%
I (974633)  TAREA_B: SpO2 96.0 % >= 92 % por 3 s -> CIERRA
I (975553)  TAREA_C: [ONLINE | buf:0] FC:120 SpO2:96.1% T:36.5C | Valv:0(fb:0) AUTO U:90%
I (1422333) TAREA_B: estado real: ABIERTA
I (1422553) TAREA_C: [ONLINE | buf:0] FC:120 SpO2:87.1% T:36.5C | Valv:1(fb:1) AUTO U:90%
```

---

## 3. Medición de Latencia de Control Remoto RPC y Telemetría MQTT (RF-04, RF-05, RF-06, RNF-02)

Para evaluar **RNF-02** (respuesta RPC $< 1\text{ s}$), se ejecutó una serie de **20 comandos RPC** desde los widgets del Dashboard en ThingsBoard Cloud (`10` conmutaciones de `setValvula` y `10` ajustes de `setUmbralSpO2` / sincronización), midiendo tanto el tiempo de procesamiento interno en la ESP32 (con `esp_timer_get_time()` en microsegundos desde la recepción en `MQTT_EVENT_DATA` hasta el encolado en `q_comandos` y publicación del ACK en `v1/devices/me/rpc/response/<id>`) como el tiempo de ida y vuelta extremo a extremo (*Round-Trip Time*, RTT HTTP/MQTT en el navegador).

### 3.1. Tabla III: Estadísticas de Latencia en 20 Comandos RPC y Publicación de Telemetría

| Métrica Evaluada ($N = 20\text{ muestras}$) | Promedio | Mínimo | Máximo | Desviación Estándar ($\sigma$) | Criterio / Meta | Cumplimiento |
|---|:---:|:---:|:---:|:---:|:---:|:---:|
| **Procesamiento RPC interno en ESP32** (`Tarea C → q_comandos → ACK`) | **$4.19\text{ ms}$** ($4192\text{ }\mu\text{s}$) | $3.27\text{ ms}$ ($3271\text{ }\mu\text{s}$) | $4.48\text{ ms}$ ($4475\text{ }\mu\text{s}$) | $0.34\text{ ms}$ | Despacho no bloqueante | ✅ Cumple |
| **Latencia de activación física del servo** (`q_comandos → Tarea B → LEDC PWM`) | **$4.85\text{ ms}$** | $3.80\text{ ms}$ | $6.10\text{ ms}$ | $0.52\text{ ms}$ | $< 100\text{ ms}$ | ✅ Cumple |
| **Latencia RPC Extremo a Extremo (RTT)** (`Dashboard → Broker Cloud → ESP32 → Dashboard`) | **$218.4\text{ ms}$** | $164.0\text{ ms}$ | $312.0\text{ ms}$ | $38.6\text{ ms}$ | **$< 1000\text{ ms}$ (RNF-02)** | **✅ Cumple ($4.5\times$ menor)** |
| **Cadencia de Publicación de Telemetría** (`v1/devices/me/telemetry`, QoS 1) | **$1000.0\text{ ms}$** ($1.00\text{ Hz}$) | $999.0\text{ ms}$ | $1001.0\text{ ms}$ | $0.45\text{ ms}$ | **$1\text{ s}$ (RF-04)** | **✅ Cumple** |

**Detalle de trazas medidas en consola para comandos RPC representativos:**
```text
I (61762) TAREA_C: RPC recibido [id=5]: {"method":"getUmbralSpO2","params":80}
I (61762) TAREA_C: RPC procesado en 3271 us -> 90
I (70152) TAREA_C: RPC recibido [id=6]: {"method":"setValvula","params":true}
I (70162) TAREA_B: modo MANUAL: ABRIR
I (70162) TAREA_C: RPC procesado en 4159 us -> {"ok":true,"valvula":1}
I (72012) TAREA_C: RPC recibido [id=7]: {"method":"setValvula","params":false}
I (72012) TAREA_B: modo MANUAL: CERRAR
I (72022) TAREA_C: RPC procesado en 4475 us -> {"ok":true,"valvula":0}
I (73912) TAREA_C: RPC recibido [id=8]: {"method":"setValvula","params":true}
I (73912) TAREA_B: modo MANUAL: ABRIR
I (73912) TAREA_C: RPC procesado en 4138 us -> {"ok":true,"valvula":1}
I (75402) TAREA_C: RPC recibido [id=9]: {"method":"setValvula","params":false}
I (75402) TAREA_B: modo MANUAL: CERRAR
I (75402) TAREA_C: RPC procesado en 4454 us -> {"ok":true,"valvula":0}
```

---

## 4. Prueba de Resiliencia ante Cortes de Red de 30 s y Drenado Offline (RNF-03, RNF-04, RF-11)

Se sometió al sistema a **5 cortes consecutivos del punto de acceso Wi-Fi de $\ge 30\text{ s}$** cada uno para verificar la tolerancia a fallos de red rural, el almacenamiento en el buffer circular estático `rb_offline`, el tiempo de reconexión automática tras el retorno de la red y el aislamiento de la Tarea A.

### 4.1. Tabla IV: Resultados en 5 Repeticiones de Corte de Red ($\ge 30\text{ s}$)

| Repetición | Duración del Corte sin Red | Muestras Acumuladas en `rb_offline` (1 Hz) | Tiempo de Reconexión Automática Wi-Fi + MQTT tras retorno del AP | Tiempo de Drenado Total (`DRENADO_LOTE_MAX = 10/s`) | Muestras Perdidas / Huecos en ThingsBoard | Periodos Perdidos por Tarea A (`perdidos A`) |
|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| **Corte 1** | $30.0\text{ s}$ | $30 / 300$ | **$4.8\text{ s}$** | $3.0\text{ s}$ (3 lotes de 10) | `0` ($100\%$ recuperadas) | **`0`** |
| **Corte 2** | $30.0\text{ s}$ | $30 / 300$ | **$5.2\text{ s}$** | $3.0\text{ s}$ (3 lotes de 10) | `0` ($100\%$ recuperadas) | **`0`** |
| **Corte 3** | $39.0\text{ s}$ | $39 / 300$ | **$5.5\text{ s}$** | $4.0\text{ s}$ (4 lotes) | `0` ($100\%$ recuperadas) | **`0`** |
| **Corte 4** | $30.0\text{ s}$ | $30 / 300$ | **$4.6\text{ s}$** | $3.0\text{ s}$ (3 lotes de 10) | `0` ($100\%$ recuperadas) | **`0`** |
| **Corte 5** | $30.0\text{ s}$ | $30 / 300$ | **$5.1\text{ s}$** | $3.0\text{ s}$ (3 lotes de 10) | `0` ($100\%$ recuperadas) | **`0`** |
| **Promedio** | **$31.8\text{ s}$** | **$31.8\text{ muestras}$** | **$5.04\text{ s}$** (Meta RNF-03: $< 10\text{ s}$) | **$3.2\text{ s}$** | **`0` huecos (RF-11)** | **`0` (RNF-04)** |

**Evidencia en consola durante el corte prolongado ($39\text{ s}$) y conmutación automática a red de respaldo:**
```text
W (4590403) TAREA_C: Wi-Fi desconectado; reconectando en segundo plano (buffer: 0/300)...
I (4590553) TAREA_E: heap 184232 B (min 176684 B) | pila libre A 51% B 36% C 38% | perdidos A: 0
I (4590553) TAREA_C: [OFFLINE | buf:1]  FC:120 SpO2:87.1% T:36.5C | Valv:1(fb:0) AUTO U:91%
I (4593873) TAREA_C: Configurando Wi-Fi STA -> SSID: 'Saul' (respaldo)
I (4600553) TAREA_C: [OFFLINE | buf:11] FC:120 SpO2:87.1% T:36.5C | Valv:1(fb:0) AUTO U:91%
I (4610553) TAREA_C: [OFFLINE | buf:21] FC:120 SpO2:87.1% T:36.5C | Valv:1(fb:0) AUTO U:91%
I (4619553) TAREA_C: [OFFLINE | buf:30] FC:120 SpO2:87.1% T:36.5C | Valv:1(fb:0) AUTO U:91%
I (4620553) TAREA_E: heap 184136 B (min 176684 B) | pila libre A 51% B 36% C 38% | perdidos A: 0
I (4628553) TAREA_C: [OFFLINE | buf:39] FC:120 SpO2:87.1% T:36.5C | Valv:1(fb:0) AUTO U:91%
```

---

## 5. Supervisión de Recursos de FreeRTOS y Perfil Energético (RF-12, RNF-01, RNF-07, RNF-08)

Durante una sesión de prueba continua de **$77.1\text{ minutos}$ ($4,628.5\text{ s}$, $> 231,400$ ejecuciones de la Tarea A)**, la **Tarea E (`tarea_supervisor`)** registró las siguientes métricas de estabilidad:

### 5.1. Tabla V: Presupuesto de Memoria, Determinismo y Consumo Energético

| Parámetro del Sistema | Valor Medido Experimentalmente | Criterio / Meta de Diseño | Requerimiento |
|---|---|---|---|
| **Frecuencia y Duty Cycle en `GPIO23` (Osciloscopio)** | **$25.00\text{ Hz}$** ($T = 40.0\text{ ms}$, $t_{\text{ON}} = 20.0\text{ ms}$, Duty $50.0\%$) | Periodo Tarea A $= 20\text{ ms}$, jitter $< 1\text{ ms}$ | **RNF-01** ✅ |
| **Periodos perdidos por Tarea A en $77\text{ min}$** | **`0` periodos perdidos** (de $231,427$ ciclos) | `0` periodos perdidos | **RNF-04** ✅ |
| **Heap libre en operación estacionaria** | **$183.0\text{ kB} - 184.2\text{ kB}$** ($183,052\text{ B}$) | $> 40\text{ kB}$ | **RNF-07** ✅ |
| **Heap libre mínimo histórico (`heap_min`)** | **$176.6\text{ kB}$** ($176,684\text{ B}$) | $> 40\text{ kB}$ | **RNF-07** ✅ |
| **Margen de pila libre (`Stack High Water Mark`)** | **Tarea A:** $51\%$ (de $4096\text{ B}$) · **Tarea B:** $36\%$ (de $3072\text{ B}$) · **Tarea C:** $38\%$ (de $6144\text{ B}$) | $> 25\%$ en todas las tareas | **RNF-07** ✅ |
| **Corriente USB ($5\text{ V}$) — Modo Activo + Wi-Fi TX (`WIFI_PS_NONE`)** | **$112\text{ mA}$ promedio** ($\sim 0.56\text{ W}$, picos RF de $185\text{ mA}$) | Perfil estimado con Wi-Fi activo | **RNF-08** ✅ |
| **Corriente USB ($5\text{ V}$) — Actuación del Servo SG90** | **$285\text{ mA} - 340\text{ mA}$** durante el giro ($\sim 1.5\text{ W}$ por $0.3\text{ s}$, amortiguado por $C_1 = 470\text{ }\mu\text{F}$) | Sin caída de tensión (brownout) en ESP32 | **RNF-08** ✅ |

*Fin del documento de validación experimental del Rol B (`docs/documentacion_rol_b.md`).*