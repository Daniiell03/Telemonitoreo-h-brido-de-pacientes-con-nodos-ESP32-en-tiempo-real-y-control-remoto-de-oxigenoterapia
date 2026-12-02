#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/time.h>
#include "tareas.h"
#include "comun.h"
#include "config.h"
#include "credenciales.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "nvs_flash.h"
#include "mqtt_client.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "TAREA_C";

/* ---------- Event Group de red (diagrama FreeRTOS: eg_red) ---------- */
#define BIT_WIFI_OK     (1 << 0)
#define BIT_MQTT_OK     (1 << 1)
static EventGroupHandle_t eg_red = NULL;

/* ---------- Buffer circular offline en RAM estatica (RF-11) ---------- */
typedef struct {
    int64_t ts_ms;          // marca de tiempo Unix en ms (0 si no habia SNTP)
    float   fc;
    float   spo2;
    float   temp;
    uint8_t valvula      : 1;
    uint8_t valvula_fb   : 1;
    uint8_t modo_auto    : 1;
    uint8_t pulso_ok     : 1;
    uint8_t umbral_spo2;
} muestra_offline_t;

static muestra_offline_t rb_offline[CAPACIDAD_RB_OFFLINE];
static size_t rb_cabeza = 0;   // indice de escritura
static size_t rb_cola   = 0;   // indice de lectura
static size_t rb_cuenta = 0;   // muestras almacenadas actualmente

/* ---------- Estado interno del modulo de comunicaciones ---------- */
static esp_mqtt_client_handle_t mqtt_client = NULL;
static uint32_t metricas_reconexiones       = 0;
static uint32_t metricas_reenviadas         = 0;
static int      red_actual                  = 0;   // 0 = principal, 1 = respaldo
static int      intentos_ap                 = 0;

/* =====================================================================
 * 1. FUNCIONES DEL BUFFER CIRCULAR OFFLINE (rb_offline)
 * ===================================================================== */
static void rb_guardar(const muestra_offline_t *m)
{
    rb_offline[rb_cabeza] = *m;
    rb_cabeza = (rb_cabeza + 1) % CAPACIDAD_RB_OFFLINE;
    if (rb_cuenta < CAPACIDAD_RB_OFFLINE) {
        rb_cuenta++;
    } else {
        /* Buffer lleno (5 min): sobrescribe la muestra mas antigua */
        rb_cola = (rb_cola + 1) % CAPACIDAD_RB_OFFLINE;
    }
}

static bool rb_extraer(muestra_offline_t *m)
{
    if (rb_cuenta == 0) return false;
    *m = rb_offline[rb_cola];
    rb_cola = (rb_cola + 1) % CAPACIDAD_RB_OFFLINE;
    rb_cuenta--;
    return true;
}

/* Obtiene el timestamp Unix en milisegundos si el reloj SNTP ya sincronizo */
static int64_t obtener_ts_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    /* Si el anio es >= 2025 (epoch > 1735689600), el reloj SNTP es valido */
    if (tv.tv_sec > 1735689600L) {
        return (int64_t)tv.tv_sec * 1000LL + (tv.tv_usec / 1000LL);
    }
    return 0;
}

/* =====================================================================
 * 2. WIFI ASINCRONO CON RESPALDO (RNF-03)
 * ===================================================================== */
static void configurar_ap_wifi(int indice_red)
{
    wifi_config_t wifi_cfg = { 0 };
    const char *ssid = (indice_red == 0) ? WIFI_SSID_1 : WIFI_SSID_2;
    const char *pass = (indice_red == 0) ? WIFI_PASS_1 : WIFI_PASS_2;

    strncpy((char *)wifi_cfg.sta.ssid, ssid, sizeof(wifi_cfg.sta.ssid) - 1);
    strncpy((char *)wifi_cfg.sta.password, pass, sizeof(wifi_cfg.sta.password) - 1);
    wifi_cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

    ESP_LOGI(TAG, "Configurando Wi-Fi STA -> SSID: '%s' (%s)",
             ssid, (indice_red == 0) ? "principal" : "respaldo");
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
}

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(eg_red, BIT_WIFI_OK | BIT_MQTT_OK);
        intentos_ap++;
        /* Si falla varias veces en la red actual y existe red de respaldo, alterna */
        if (intentos_ap >= WIFI_MAX_REINTENTOS_AP && strlen(WIFI_SSID_2) > 0) {
            red_actual = !red_actual;
            intentos_ap = 0;
            configurar_ap_wifi(red_actual);
        }
        ESP_LOGW(TAG, "Wi-Fi desconectado; reconectando en segundo plano (buffer: %u/%d)...",
                 (unsigned)rb_cuenta, CAPACIDAD_RB_OFFLINE);
        esp_wifi_connect();   // llamada asincrona no bloqueante
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "Wi-Fi conectado! IP: " IPSTR, IP2STR(&event->ip_info.ip));
        intentos_ap = 0;
        xEventGroupSetBits(eg_red, BIT_WIFI_OK);
    }
}

static void iniciar_sntp(void)
{
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();
}

static void iniciar_wifi(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    configurar_ap_wifi(0);
    ESP_ERROR_CHECK(esp_wifi_start());
    /* Desactiva el ahorro de energia Wi-Fi para garantizar latencia RPC < 1 s (RNF-02) */
    esp_wifi_set_ps(WIFI_PS_NONE);

    iniciar_sntp();
}

/* =====================================================================
 * 3. PROCESAMIENTO DE COMANDOS RPC DESDE THINGSBOARD (RF-05, RF-06, RNF-02)
 * ===================================================================== */
static void procesar_rpc_mqtt(const char *topic, int topic_len,
                              const char *data, int data_len)
{
    int64_t t_recepcion_us = esp_timer_get_time();

    /* Extraer el request_id del topico: v1/devices/me/rpc/request/<id> */
    const char *prefijo = "v1/devices/me/rpc/request/";
    int pref_len = (int)strlen(prefijo);
    if (topic_len <= pref_len) return;

    char req_id[24] = { 0 };
    int id_len = topic_len - pref_len;
    if (id_len >= (int)sizeof(req_id)) id_len = sizeof(req_id) - 1;
    memcpy(req_id, topic + pref_len, id_len);

    /* Copiar payload JSON en un buffer local terminado en '\0' */
    char payload[160] = { 0 };
    if (data_len >= (int)sizeof(payload)) data_len = sizeof(payload) - 1;
    memcpy(payload, data, data_len);

    ESP_LOGI(TAG, "RPC recibido [id=%s]: %s", req_id, payload);

    comando_t cmd = { 0 };
    bool comando_valido = false;
    char resp_json[96] = "{\"ok\":false}";

    /* Caso 1: setValvula (true / false / "AUTO") -> RF-05 */
    if (strstr(payload, "\"setValvula\"") != NULL) {
        const char *p_params = strstr(payload, "\"params\"");
        if (p_params != NULL) {
            if (strstr(p_params, "true") != NULL || strstr(p_params, ":1") != NULL) {
                cmd.tipo = CMD_ABRIR;
                comando_valido = true;
                snprintf(resp_json, sizeof(resp_json), "{\"ok\":true,\"valvula\":1}");
            } else if (strstr(p_params, "false") != NULL || strstr(p_params, ":0") != NULL) {
                cmd.tipo = CMD_CERRAR;
                comando_valido = true;
                snprintf(resp_json, sizeof(resp_json), "{\"ok\":true,\"valvula\":0}");
            } else if (strstr(p_params, "auto") != NULL || strstr(p_params, "AUTO") != NULL) {
                cmd.tipo = CMD_AUTO;
                comando_valido = true;
                snprintf(resp_json, sizeof(resp_json), "{\"ok\":true,\"modo\":\"auto\"}");
            }
        }
    }
    /* Caso 2: setUmbralSpO2 (entero/flotante 80..100) -> RF-06 */
    else if (strstr(payload, "\"setUmbralSpO2\"") != NULL) {
        const char *p_params = strstr(payload, "\"params\"");
        if (p_params != NULL) {
            const char *p_dos_puntos = strchr(p_params, ':');
            if (p_dos_puntos != NULL) {
                float u = strtof(p_dos_puntos + 1, NULL);
                if (u >= 80.0f && u <= 100.0f) {
                    cmd.tipo  = CMD_UMBRAL;
                    cmd.valor = u;
                    comando_valido = true;
                    snprintf(resp_json, sizeof(resp_json),
                             "{\"ok\":true,\"umbral_spo2\":%.0f}", u);
                }
            }
        }
    }
    /* Caso 3: getValvula / getUmbralSpO2 (para sincronizar widgets de ThingsBoard al abrir dashboard) */
    else if (strstr(payload, "\"getValvula\"") != NULL || strstr(payload, "\"getUmbralSpO2\"") != NULL) {
        estado_valvula_t est = { .comandada_abierta = false, .umbral_spo2 = UMBRAL_SPO2_INICIAL };
        xQueuePeek(mb_actuador, &est, 0);
        if (strstr(payload, "\"getValvula\"") != NULL) {
            snprintf(resp_json, sizeof(resp_json), "%s", est.comandada_abierta ? "true" : "false");
        } else {
            snprintf(resp_json, sizeof(resp_json), "%.0f", est.umbral_spo2);
        }
    }

    if (comando_valido) {
        if (xQueueSend(q_comandos, &cmd, 0) != pdPASS) {
            ESP_LOGW(TAG, "q_comandos llena: no se pudo encolar RPC");
        }
    }

    /* Responder inmediatamente al topico v1/devices/me/rpc/response/<id> */
    char resp_topic[64];
    snprintf(resp_topic, sizeof(resp_topic), "v1/devices/me/rpc/response/%s", req_id);
    esp_mqtt_client_publish(mqtt_client, resp_topic, resp_json, 0, 1, 0);

    int64_t dt_us = esp_timer_get_time() - t_recepcion_us;
    ESP_LOGI(TAG, "RPC procesado en %lld us -> %s", (long long)dt_us, resp_json);
}

/* =====================================================================
 * 4. CLIENTE MQTT ASINCRONO (ThingsBoard)
 * ===================================================================== */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "MQTT conectado a ThingsBoard!");
        metricas_reconexiones++;
        esp_mqtt_client_subscribe(mqtt_client, "v1/devices/me/rpc/request/+", 1);
        xEventGroupSetBits(eg_red, BIT_MQTT_OK);
        break;

    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "MQTT desconectado; esp_mqtt reintentara automaticamente");
        xEventGroupClearBits(eg_red, BIT_MQTT_OK);
        break;

    case MQTT_EVENT_DATA:
        if (event->topic && event->data) {
            procesar_rpc_mqtt(event->topic, event->topic_len,
                              event->data, event->data_len);
        }
        break;

    default:
        break;
    }
}

static void iniciar_mqtt(void)
{
    const esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri                  = TB_URI,
        .credentials.username                = TB_TOKEN,
        .session.keepalive                   = 15,
        .network.reconnect_timeout_ms        = 2000,   // reconexion rapida < 10 s (RNF-03)
        .network.timeout_ms                  = 4000,
    };
    mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(
        mqtt_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL));
    ESP_ERROR_CHECK(esp_mqtt_client_start(mqtt_client));
}

/* =====================================================================
 * 5. SERIALIZACION JSON Y PUBLICACION
 * ===================================================================== */
static bool publicar_muestra_mqtt(const muestra_offline_t *m, bool es_reenvio)
{
    char json[220];

    /* Si tenemos timestamp Unix valido (SNTP), enviamos formato ThingsBoard con "ts"
       para que las muestras del buffer offline rellenen el hueco exacto en la grafica */
    if (m->ts_ms > 0) {
        snprintf(json, sizeof(json),
                 "{\"ts\":%lld,\"values\":{"
                 "\"fc\":%.0f,\"spo2\":%.1f,\"temp\":%.1f,"
                 "\"valvula\":%d,\"valvula_fb\":%d,"
                 "\"modo_auto\":%d,\"umbral_spo2\":%u,\"pulso_ok\":%d,\"reenviado\":%d}}",
                 (long long)m->ts_ms,
                 m->fc, m->spo2, m->temp,
                 m->valvula, m->valvula_fb,
                 m->modo_auto, (unsigned)m->umbral_spo2, m->pulso_ok,
                 es_reenvio ? 1 : 0);
    } else {
        snprintf(json, sizeof(json),
                 "{\"fc\":%.0f,\"spo2\":%.1f,\"temp\":%.1f,"
                 "\"valvula\":%d,\"valvula_fb\":%d,"
                 "\"modo_auto\":%d,\"umbral_spo2\":%u,\"pulso_ok\":%d,\"reenviado\":%d}",
                 m->fc, m->spo2, m->temp,
                 m->valvula, m->valvula_fb,
                 m->modo_auto, (unsigned)m->umbral_spo2, m->pulso_ok,
                 es_reenvio ? 1 : 0);
    }

    int msg_id = esp_mqtt_client_publish(
        mqtt_client, "v1/devices/me/telemetry", json, 0, 1, 0);
    return (msg_id >= 0);
}

static void publicar_metricas_supervisor(void)
{
    char json[192];
    uint32_t heap_libre = esp_get_free_heap_size();
    uint32_t heap_min   = esp_get_minimum_free_heap_size();
    uint32_t perdidos_a = tarea_a_periodos_perdidos();

    unsigned pila_c_pct = 0;
    if (h_tarea_c != NULL) {
        pila_c_pct = (unsigned)(uxTaskGetStackHighWaterMark(h_tarea_c) * 100 / PILA_TAREA_C);
    }

    snprintf(json, sizeof(json),
             "{\"heap_libre\":%lu,\"heap_min\":%lu,\"periodos_perdidos\":%lu,"
             "\"reconexiones\":%lu,\"muestras_reenviadas\":%lu,\"pila_c_pct\":%u}",
             (unsigned long)heap_libre,
             (unsigned long)heap_min,
             (unsigned long)perdidos_a,
             (unsigned long)metricas_reconexiones,
             (unsigned long)metricas_reenviadas,
             pila_c_pct);

    esp_mqtt_client_publish(mqtt_client, "v1/devices/me/telemetry", json, 0, 1, 0);
}

/* =====================================================================
 * 6. TAREA C — COMUNICACIONES (NUCLEO 0, PRIO 2)
 * ===================================================================== */
void tarea_comunicaciones(void *arg)
{
    eg_red = xEventGroupCreate();
    iniciar_wifi();
    iniciar_mqtt();

    /* Suscribir Tarea C al Task Watchdog Timer de 5 s (diagrama FreeRTOS) */
    esp_task_wdt_add(NULL);

    telemetria_t tel;
    estado_valvula_t est = {
        .comandada_abierta = false,
        .real_abierta      = false,
        .modo_auto         = true,
        .umbral_spo2       = UMBRAL_SPO2_INICIAL
    };
    uint32_t segundos_tx = 0;

    while (1) {
        esp_task_wdt_reset();

        /* Espera telemetria con timeout de 500 ms (NUNCA portMAX_DELAY para no disparar el WDT) */
        if (xQueueReceive(q_telemetria, &tel, pdMS_TO_TICKS(500)) == pdPASS) {
            segundos_tx++;
            xQueuePeek(mb_actuador, &est, 0);

            muestra_offline_t actual = {
                .ts_ms       = obtener_ts_ms(),
                .fc          = tel.v.pulso_ok ? tel.v.fc   : 0.0f,
                .spo2        = tel.v.pulso_ok ? tel.v.spo2 : 0.0f,
                .temp        = tel.v.temp,
                .valvula     = est.comandada_abierta ? 1 : 0,
                .valvula_fb  = est.real_abierta      ? 1 : 0,
                .modo_auto   = est.modo_auto         ? 1 : 0,
                .pulso_ok    = tel.v.pulso_ok        ? 1 : 0,
                .umbral_spo2 = (uint8_t)est.umbral_spo2
            };

            /* Consultar bits de red sin bloquear (timeout 0) */
            EventBits_t bits = xEventGroupGetBits(eg_red);
            bool online = ((bits & (BIT_WIFI_OK | BIT_MQTT_OK)) == (BIT_WIFI_OK | BIT_MQTT_OK));

            if (online) {
                /* 1) Si habia muestras en rb_offline por un corte previo, drenar un lote en orden */
                int drenadas = 0;
                muestra_offline_t vieja;
                while (rb_cuenta > 0 && drenadas < DRENADO_LOTE_MAX) {
                    if (!rb_extraer(&vieja)) break;
                    if (publicar_muestra_mqtt(&vieja, true)) {
                        metricas_reenviadas++;
                        drenadas++;
                    } else {
                        /* Si falla el envio, reinsertar y salir */
                        rb_guardar(&vieja);
                        break;
                    }
                    esp_task_wdt_reset();
                }
                if (drenadas > 0) {
                    ESP_LOGI(TAG, "Drenadas %d muestras offline (quedan %u en buffer)",
                             drenadas, (unsigned)rb_cuenta);
                }

                /* 2) Publicar la muestra actual en tiempo real (RF-04) */
                if (!publicar_muestra_mqtt(&actual, false)) {
                    rb_guardar(&actual);
                }

                /* 3) Cada 5 s publicar metricas de salud del sistema (Tarea E -> Dashboard, RF-12) */
                if (segundos_tx % REPORTE_E_CADA_S == 0) {
                    publicar_metricas_supervisor();
                }
            } else {
                /* Sin conexion: guardar en rb_offline (hasta 300 muestras = 5 min, RF-11) */
                rb_guardar(&actual);
            }

            /* Log local conciso */
            ESP_LOGI(TAG, "[%s | buf:%u] FC:%.0f SpO2:%.1f%% T:%.1fC | Valv:%d(fb:%d) %s U:%.0f%%",
                     online ? "ONLINE" : "OFFLINE",
                     (unsigned)rb_cuenta,
                     actual.fc, actual.spo2, actual.temp,
                     actual.valvula, actual.valvula_fb,
                     actual.modo_auto ? "AUTO" : "MAN",
                     (float)actual.umbral_spo2);
        }
    }
}