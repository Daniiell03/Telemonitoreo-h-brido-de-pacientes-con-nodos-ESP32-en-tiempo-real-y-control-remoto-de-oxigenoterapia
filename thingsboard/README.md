# Plataforma Cloud (ThingsBoard) — Telemonitoreo Híbrido de Pacientes

Documentación de la configuración de conectividad MQTT, procesamiento de reglas de alarma y panel de control remoto (RPC) implementados por el **Rol B — Conectividad y Nube (Saúl Quesada)**.

## 1. Archivos Exportables en este Directorio

| Archivo | Descripción |
|---|---|
| `rule_chain_telemonitoreo.json` / `rule_chain_alarmas.json` | Cadena de reglas exportada (`Telemonitoreo Reglas Alarmas`) que evalúa signos vitales en tiempo real y gestiona el ciclo de vida (creación y despeje automático) de las alarmas clínicas (**RF-09**). |
| `dashboard_telemonitoreo.json` | Dashboard exportado (*Panel de enfermería*) con tarjetas KPI, gráficas de series de tiempo (20 min), interruptores y perillas RPC bidireccionales, indicador LED de final de carrera, tabla de alarmas y panel de supervisión de FreeRTOS (**Tarea E**). |

---

## 2. Contrato de Comunicación MQTT (`Tarea C` ↔ ThingsBoard)

- **Broker:** `mqtt://mqtt.thingsboard.cloud:1883`
- **Autenticación:** Token de dispositivo (`TB_TOKEN` definido localmente en `firmware/main/credenciales.h`, excluido del repositorio mediante `.gitignore` según **RNF-10**).
- **Calidad de servicio (QoS):** QoS 1 (*At least once*) y modo Wi-Fi sin ahorro de energía (`WIFI_PS_NONE`) para garantizar entrega confiable y latencia RPC $< 1\text{ s}$ (**RNF-02**).

### 2.1. Publicación de Telemetría (1 Hz — RF-04 y RF-11)
- **Tópico:** `v1/devices/me/telemetry`
- **Payload JSON con marca de tiempo SNTP (para reenvío offline sin huecos):**

```json
{
  "ts": 1764705600000,
  "values": {
    "fc": 120,
    "spo2": 87.1,
    "temp": 36.5,
    "valvula": 1,
    "valvula_fb": 1,
    "modo_auto": 1,
    "umbral_spo2": 90,
    "pulso_ok": 1,
    "reenviado": 0
  }
}
```

*Nota sobre operación offline (`rb_offline`):* Cuando una muestra proviene del buffer circular estático `rb_offline` (capacidad de 300 muestras = 5 min a 1 Hz) tras recuperar la conexión Wi-Fi/MQTT, conserva su timestamp Unix `ts` original en milisegundos (obtenido por SNTP) y marca `"reenviado": 1`, insertándose en el instante exacto de la base de datos de series de tiempo de ThingsBoard sin dejar huecos en las gráficas.

### 2.2. Publicación de Métricas del Supervisor (cada 5 s — RF-12)
- **Tópico:** `v1/devices/me/telemetry`
- **Payload JSON:**

```json
{
  "heap_libre": 183052,
  "heap_min": 176684,
  "periodos_perdidos": 0,
  "reconexiones": 1,
  "muestras_reenviadas": 30,
  "pila_c_pct": 38
}
```

### 2.3. Comandos RPC Bidireccionales (RF-05, RF-06, RNF-02)
- **Suscripción de solicitud:** `v1/devices/me/rpc/request/+`
- **Publicación de respuesta:** `v1/devices/me/rpc/response/<request_id>`

| Método RPC | Dirección | Parámetro (`params`) | Acción en el Nodo ESP32 | Respuesta JSON |
|---|---|---|---|---|
| `setValvula` | Nube → Nodo | `true` / `false` | Encola `CMD_ABRIR` o `CMD_CERRAR` en `q_comandos` → Tarea B pasa a modo `MANUAL` y acciona el servo SG90 (`GPIO18`). | `{"ok":true,"valvula":1}` |
| `setUmbralSpO2` | Nube → Nodo | `80` a `100` (%) | Encola `CMD_UMBRAL` en `q_comandos` → Tarea B actualiza `umbral_spo2` y activa modo `AUTO`. | `{"ok":true,"umbral_spo2":91}` |
| `getValvula` | Nube → Nodo | `{}` | Consulta `mb_actuador` (`xQueuePeek`) para sincronizar el estado inicial del Switch en el Dashboard. | `true` / `false` |
| `getUmbralSpO2` | Nube → Nodo | `{}` | Consulta `mb_actuador` (`xQueuePeek`) para sincronizar el valor inicial del Knob en el Dashboard. | `90` |

---

## 3. Cadena de Reglas y Alarmas (`RF-09`)

La cadena `Telemonitoreo Reglas Alarmas` se invoca desde el `Root Rule Chain` tras el nodo `Save Timeseries` (además de enlazar `Post telemetry` a `Save Attributes` para actualización instantánea de indicadores de estado):

| Condición Evaluada (Filtro JS) | Tipo de Alarma | Severidad | Condición de Despeje Automático (`Clear Alarm`) |
|---|---|---|---|
| `msg.spo2 > 0 && msg.spo2 < 90` | `SpO2 Baja (< 90%)` | **CRÍTICA (`CRITICAL`)** | `msg.spo2 >= 90` |
| `msg.fc > 0 && (msg.fc < 50 \|\| msg.fc > 120)` | `FC Fuera de Rango (50-120 lpm)` | **MAYOR (`MAJOR`)** | `msg.fc >= 50 && msg.fc <= 120` |
| `msg.temp > 38.0` | `Fiebre (T > 38 C)` | **MAYOR (`MAJOR`)** | `msg.temp <= 38.0` |
| Evento `Inactivity Event` (`inactivityTimeout = 10000 ms`) | `Sin telemetría (> 10 s)` | **MENOR (`MINOR`)** | Evento `Activity Event` al recibir nueva trama |

