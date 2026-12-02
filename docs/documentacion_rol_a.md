# Documentación Técnica y Validación Experimental — Rol A: Edge y FreeRTOS

**Instituto Tecnológico de Costa Rica — Escuela de Ingeniería Electrónica**  
**Curso:** Taller de Sistemas Embebidos · II Semestre 2026  
**Proyecto III:** *Telemonitoreo híbrido de pacientes con nodos ESP32 en tiempo real y control remoto de oxigenoterapia*  
**Responsable del Documento:** Daniel Chavarría (**Rol A — Edge y FreeRTOS**)  
**Integración con:** Saúl Quesada (**Rol B — Conectividad y Nube**)  
**Fecha:** 02 de diciembre de 2026

---

## 1. Resumen Ejecutivo del Rol A

Este documento detalla la implementación y validación del **Rol A (Edge y FreeRTOS)**: el firmware de tiempo real del nodo y el montaje del **Nodo 1 (paciente real)**. El alcance comprende:

1. **Arquitectura FreeRTOS del nodo (ESP-IDF v5.5.6, ESP32 a 240 MHz):** tareas A (muestreo, 20 ms), B (control de la válvula), D (pantalla), E (supervisor) y Ambiente (DHT22), con asignación explícita de núcleos y prioridades, comunicación por colas, buzones y mutex, y supervisión por *Task Watchdog*.
2. **Drivers y procesamiento local:** bus I2C con mutex, MAX30102 (FIFO a 100 muestras/s), OLED SSD1306 128×32, DHT22 con driver propio, servo por LEDC y switch de retroalimentación; algoritmo de FC y SpO₂ con filtrado de artefactos.
3. **Control local de oxigenoterapia:** histéresis, retardo de control de 3 s, modos automático/manual y detección de "válvula trabada", operando sin depender de la red.
4. **Montaje y validación del Nodo 1:** pruebas con hardware real y medición de periodicidad (jitter) de la Tarea A con osciloscopio.

---

## 2. Hardware del Nodo 1 (Paciente Real)

| Componente | Conexión | Notas |
|---|---|---|
| ESP32 DevKit (ESP-WROOM-32, CP2102) | USB a la laptop | Flash de 4 MB, CPU a 240 MHz (`sdkconfig.defaults`) |
| MAX30102 (FC y SpO₂, I2C 0x57) | VIN→3.3 V, GND, SDA→GPIO21, SCL→GPIO22 | RD, IRD e INT sin conectar |
| OLED SSD1306 0.91" 128×32 (I2C 0x3C) | VCC→3.3 V, GND, SDA→GPIO21, SCL→GPIO22 | Comparte el bus con el MAX30102 |
| Pull-ups externas del bus I2C | SDA–3.3 V: 2.2 kΩ · SCL–3.3 V: 1.2 kΩ | Necesarias por las pull-ups a 1.8 V del módulo MAX30102 (ver §6) |
| DHT22 (temperatura y humedad) | VCC→3.3 V, DATA→GPIO4, GND | Lectura cada 2 s |
| Servo SG90 (válvula de O₂ simulada) | Señal→GPIO18, alimentación 5 V, GND común | Capacitores de desacople cerca del servo |
| Switch SPDT (retroalimentación) | Común→GPIO19, extremo→GND | Pull-up interna; 0 = abierta |
| Punto de prueba | GPIO23 | Se conmuta en cada ciclo de la Tarea A (osciloscopio) |

El bus I2C opera a **400 kHz**. Las alimentaciones se distribuyen en filas cortas de la protoboard (no en los rieles largos), y todas las tierras son comunes.

---

## 3. Arquitectura de Software (FreeRTOS)

### 3.1. Tareas, Núcleos y Prioridades

| Tarea | Función | Núcleo | Prioridad | Periodo | Pila |
|---|---|---|---|---|---|
| **A — Muestreo** | Vacía la FIFO del MAX30102, calcula FC/SpO₂, publica vitales | 1 | 5 | 20 ms | 4096 B |
| **B — Control** | Comandos, histéresis, servo y retroalimentación | 1 | 4 | 100 ms | 3072 B |
| **D — Pantalla** | Muestra vitales y estado de la válvula en la OLED | 1 | 3 | 500 ms | 4096 B |
| **Ambiente** | Lee el DHT22 | 0 | 3 | 2000 ms | 3072 B |
| **C — Comunicaciones** (Rol B) | Wi-Fi, MQTT, RPC y buffer offline | 0 | 2 | — | 6144 B |
| **E — Supervisor** | Pilas, heap y periodos perdidos | 0 | 1 | 1000 ms | 3072 B |

Las tareas de tiempo real (A, B, D) están en el **Núcleo 1**; la red y las tareas que pueden bloquear (C, Ambiente, E) están en el **Núcleo 0** (**RNF-04**). La Tarea A usa `xTaskDelayUntil` y cuenta como "periodo perdido" cada vez que la función indica que el plazo ya había pasado.

### 3.2. Comunicación entre Tareas (RNF-06)

- **`mb_vitales`** (buzón A → B, C, D): último dato de FC, SpO₂, temperatura y validez del pulso (`xQueueOverwrite` / `xQueuePeek`).
- **`mb_ambiente`** (buzón Ambiente → A): última temperatura y humedad del DHT22.
- **`mb_actuador`** (buzón B → C, D): estado comandado y real de la válvula, modo y umbral.
- **`q_telemetria`** (cola A → C) y **`q_comandos`** (cola C → B, comandos RPC).
- **`mtx_i2c`**: mutex con herencia de prioridad que protege el bus compartido por el MAX30102 y la OLED. La Tarea D envía la pantalla página por página, liberando el mutex entre páginas para no retrasar a la Tarea A.
- **Task Watchdog (5 s)**: las tareas A y B se suscriben y lo alimentan en cada ciclo.

### 3.3. Creación del Bus I2C en el Núcleo 1

En ESP-IDF, la interrupción de un periférico se asigna al núcleo que lo inicializa. El bus I2C se crea desde una tarea temporal fijada al **Núcleo 1** (`tarea_init_i2c`), que notifica a `app_main` al terminar y se elimina. Así, la interrupción del I2C vive junto a la Tarea A y no se ve afectada por las secciones críticas del Núcleo 0.

---

## 4. Procesamiento de Señales

### 4.1. Frecuencia Cardíaca y SpO₂ (MAX30102)

1. **Detección de dedo:** señal IR > 50 000.
2. **Componente DC:** promedio exponencial lento (α = 0.02); **AC:** señal menos DC, suavizada (α = 0.3).
3. **Latido:** cruce por cero descendente de la onda AC, con periodo refractario de 300 ms (máx. 200 lpm) e intervalos válidos hasta 1500 ms.
4. **Filtro de saltos:** un intervalo nuevo se descarta si se aleja más de ±30 % del promedio actual; tres rechazos seguidos se interpretan como un cambio real de ritmo y reinician la lista.
5. **FC** = 60 000 / promedio de los últimos 4 intervalos; se exige un mínimo de **3 intervalos** antes de reportarla.
6. **SpO₂:** R = (AC_rojo/DC_rojo)/(AC_IR/DC_IR); SpO₂ = 110 − 25·R, limitada a 70–100 % y suavizada. Solo se calcula con latidos aceptados por el filtro.
7. Si no hay pulso válido, el sistema reporta "sin pulso válido" en lugar de un valor estimado.

### 4.2. Nodo Emulado (validación de plausibilidad)

El mismo firmware compila para el Nodo 2 (`NODO_EMULADO = 1`), leyendo el generador y los potenciómetros por ADC1. Para no confundir ruido con pulso (por ejemplo, con un pin desconectado), cualquier intervalo fuera de 40–180 lpm reinicia la lista, y se exigen 4 intervalos regulares (el más largo ≤ 1.25 × el más corto).

---

## 5. Control Local de la Válvula (Tarea B)

- **Modo automático con histéresis:** abre si SpO₂ < umbral (90 % por defecto) y cierra si SpO₂ ≥ umbral + 2 %. Solo actúa con pulso válido.
- **Retardo de control de 3 s:** la condición debe sostenerse 3 s seguidos para mover la válvula; una lectura aislada (por movimiento del dedo) no la acciona. El cronómetro se reinicia si la condición se interrumpe o se pierde el pulso.
- **Modo manual:** por RPC (`setValvula`) o por consola; `setUmbralSpO2` cambia el umbral y regresa a automático.
- **Detección de válvula trabada:** si el estado comandado y el del switch difieren más de 1 s, se genera una advertencia.
- **Seguridad:** la válvula arranca cerrada, y el control funciona aunque no haya red.

---

## 6. Problemas Encontrados y Soluciones

| Problema | Causa | Solución |
|---|---|---|
| Errores intermitentes del bus I2C (`bus busy`, `timeout`) al conectar el MAX30102 | El módulo tiene pull-ups de 4.7 kΩ a 1.8 V; combinadas con las de la OLED, el nivel alto quedaba ≈ 2.3 V, bajo el umbral de la ESP32 (≈ 2.5 V) | Pull-ups externas a 3.3 V: 2.2 kΩ (SDA) y 1.2 kΩ (SCL). Con 10 kΩ no era suficiente |
| Módulos sin alimentación | Rieles largos de la protoboard cortados a la mitad | Distribución de alimentación en filas cortas, cerca de la ESP32 |
| El servo zumbaba sin girar | Corriente insuficiente desde el USB (servo + Wi-Fi) | Servo alimentado a 5 V directo, con capacitores de desacople y tierra común |
| La Tarea A perdía 1 periodo por cada lectura del DHT22 | La librería del DHT22 deshabilitaba las interrupciones del Núcleo 0 durante toda la lectura (incluida la señal de inicio); ahí se incrementa el tick de FreeRTOS, que se congelaba y luego saltaba | Driver propio: señal de inicio con interrupciones habilitadas y sección crítica solo para los 40 bits (~4 ms), más el bus I2C creado en el Núcleo 1 |
| Saltos de FC (110–150 lpm) al mover el dedo | Latidos falsos acortaban los intervalos | Filtro de saltos de ±30 % y mínimo de 3 intervalos |
| La válvula se abría por una sola lectura baja al colocar el dedo | Primeras ondas deformadas | Retardo de control de 3 s |

El diagnóstico del DHT22 se confirmó experimentalmente: al leerlo cada 10 s en lugar de cada 2 s, los periodos perdidos pasaron a 1 cada 10 s; tras el cambio de driver, el contador quedó en 0.

---

## 7. Resultados de Verificación

| Prueba | Resultado |
|---|---|
| Periodicidad de la Tarea A (osciloscopio, GPIO23) | 25.0007 Hz promedio (periodo de 20 ms por semiciclo) |
| Jitter de la Tarea A (persistencia infinita, peor caso: dedo, servo y RPC activos) | ≈ 1.4 ms pico a pico (≈ ±0.7 ms) |
| Periodos perdidos de la Tarea A (**RNF-01**) | 0 durante más de 11 min con Wi-Fi, MQTT y RPC activos |
| Memoria (**RNF-07**) | Heap libre mínimo ≈ 169.6 kB con la integración completa (> 40 kB) |
| Margen de pila (meta > 25 %) | A: 51 % · B: 41 % · C: 60 % |
| Procesamiento interno de RPC (de la Tarea C a la Tarea B) | 2.2 a 5.0 ms |
| Retroalimentación de la válvula | "Válvula trabada" detectada a 1 s cuando la orden y el switch no coinciden |
| Control automático | Apertura tras 3 s con SpO₂ bajo el umbral y cierre tras 3 s sobre umbral + 2 % |

El jitter observado no afecta la medición: el MAX30102 muestrea con su propio reloj y almacena en su FIFO, y la Tarea A solo la vacía, por lo que el espaciado entre muestras no depende del instante en que se ejecuta la tarea.

---

## 8. Limitaciones

- La SpO₂ usa una fórmula empírica sin calibración contra un oxímetro de referencia; los valores dependen de la colocación del dedo y de la luz ambiental.
- La temperatura del Nodo 1 es ambiental (DHT22), no corporal.
- El servo y el switch representan una válvula real; no hay flujo de oxígeno.
