# Plataforma Cloud (ThingsBoard) — Telemonitoreo Híbrido de Pacientes

Documentación de la configuración de conectividad MQTT, procesamiento de reglas de alarma y panel de control remoto (RPC) implementados por el **Rol B (Conectividad y Nube)**.

## 1. Archivos en este directorio

| Archivo | Descripción |
|---|---|
| `rule_chain_telemonitoreo.json` | Cadena de reglas exportada (`Telemonitoreo Reglas Alarmas`) que evalúa signos vitales en tiempo real y gestiona el ciclo de vida (creación y despeje automático) de las alarmas clínicas (RF-09). |
| `dashboard_telemonitoreo.json` | Dashboard exportado (*Panel de enfermería*) con tarjetas KPI, gráficas de series de tiempo, interruptores/perillas RPC bidireccionales, indicador LED de final de carrera, tabla de alarmas y panel de supervisión de FreeRTOS. |

---

## 2. Contrato de Comunicación MQTT (`Tarea C` ↔ ThingsBoard)

- **Broker:** `mqtt://mqtt.thingsboard.cloud:1883`
- **Autenticación:** Token de dispositivo (`TB_TOKEN` definido localmente en `firmware/main/credenciales.h`, excluido del repositorio mediante `.gitignore` según **RNF-10**).
- **Calidad de servicio (QoS):** QoS 1 (*At least once*) y `WIFI_PS_NONE` para garantizar entrega confiable y latencia RPC $< 1\text{ s}$ (**RNF-02**).

### 2.1. Publicación de Telemetría (1 Hz — RF-04 y RF-11)
- **Tópico:** `v1/devices/me/telemetry`
- **Formato con marca de tiempo SNTP (para reenvío offline sin huecos):**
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