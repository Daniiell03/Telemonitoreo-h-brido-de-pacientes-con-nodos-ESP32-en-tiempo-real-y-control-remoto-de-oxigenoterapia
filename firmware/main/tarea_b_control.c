#include "tareas.h"
#include "comun.h"
#include "config.h"
#include "servo.h"
#include "esp_task_wdt.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"

static const char *TAG = "TAREA_B";

void tarea_control(void *arg)
{
    estado_valvula_t est = {
        .comandada_abierta = false, .real_abierta = false,
        .modo_auto = true, .umbral_spo2 = UMBRAL_SPO2_INICIAL
    };
    bool aviso_dado = false;
    int64_t inicio_diferencia = 0;
    int64_t inicio_cambio = 0;               // cronometro del retardo de control
    comando_t cmd;
    vitales_t v;

    servo_pulso_us(SERVO_US_CERRADA);        // arranca cerrada (seguridad)
    esp_task_wdt_add(NULL);                  // vigilame

    while (1) {
        bool orden_nueva = false;
        bool orden_abrir = est.comandada_abierta;

        /* 1) comandos (RPC o teclado), o despertar cada 100 ms */
        if (xQueueReceive(q_comandos, &cmd, pdMS_TO_TICKS(PERIODO_B_MS)) == pdPASS) {
            if (cmd.tipo == CMD_AUTO) {
                est.modo_auto = true;
                ESP_LOGI(TAG, "modo AUTOMATICO");
            } else if (cmd.tipo == CMD_UMBRAL) {
                if (cmd.valor >= 80.0f && cmd.valor <= 100.0f) {
                    est.umbral_spo2 = cmd.valor;
                    est.modo_auto   = true;   // al fijar umbral por RPC, asegura control auto
                    ESP_LOGI(TAG, "nuevo umbral SpO2 por RPC: %.0f %% (modo AUTO)", est.umbral_spo2);
                } else {
                    ESP_LOGW(TAG, "umbral SpO2 fuera de rango (%.1f %%)", cmd.valor);
                }
            } else {
                est.modo_auto = false;
                orden_abrir = (cmd.tipo == CMD_ABRIR);
                orden_nueva = true;
                ESP_LOGI(TAG, "modo MANUAL: %s", orden_abrir ? "ABRIR" : "CERRAR");
            }
        }

        /* 2) control automatico: histeresis + retardo (la condicion debe sostenerse) */
        if (est.modo_auto && xQueuePeek(mb_vitales, &v, 0) == pdPASS && v.pulso_ok) {
            bool pide_abrir  = !est.comandada_abierta && v.spo2 < est.umbral_spo2;
            bool pide_cerrar =  est.comandada_abierta && v.spo2 >= est.umbral_spo2 + HISTERESIS_SPO2;

            if (pide_abrir || pide_cerrar) {
                int64_t ahora = esp_timer_get_time();
                if (inicio_cambio == 0) {
                    inicio_cambio = ahora;                               // arranca el cronometro
                } else if (ahora - inicio_cambio >= RETARDO_CONTROL_MS * 1000LL) {
                    orden_abrir = pide_abrir;  orden_nueva = true;       // se sostuvo: actuar
                    inicio_cambio = 0;
                    if (pide_abrir)
                        ESP_LOGW(TAG, "SpO2 %.1f %% < %.0f %% por %d s -> ABRE",
                                 v.spo2, est.umbral_spo2, RETARDO_CONTROL_MS / 1000);
                    else
                        ESP_LOGI(TAG, "SpO2 %.1f %% >= %.0f %% por %d s -> CIERRA",
                                 v.spo2, est.umbral_spo2 + HISTERESIS_SPO2, RETARDO_CONTROL_MS / 1000);
                }
            } else {
                inicio_cambio = 0;                                       // la racha se corto
            }
        } else {
            inicio_cambio = 0;                     // manual o sin pulso valido: no cuenta
        }

        /* 3) aplicar la orden al servo (unico lugar que toca el actuador) */
        if (orden_nueva && orden_abrir != est.comandada_abierta) {
            est.comandada_abierta = orden_abrir;
            servo_pulso_us(orden_abrir ? SERVO_US_ABIERTA : SERVO_US_CERRADA);
            aviso_dado = false;
        }

        /* 4) retroalimentacion: 0 = palanca presionada = abierta */
        bool lectura = (gpio_get_level(PIN_SWITCH) == 0);
        if (lectura != est.real_abierta) {
            est.real_abierta = lectura;
            ESP_LOGI(TAG, "estado real: %s", lectura ? "ABIERTA" : "CERRADA");
        }
        if (est.comandada_abierta != est.real_abierta) {
            if (inicio_diferencia == 0) {
                inicio_diferencia = esp_timer_get_time();          // arranca cronometro
            } else if (!aviso_dado &&
                       esp_timer_get_time() - inicio_diferencia > TIEMPO_TRABADA_MS * 1000LL) {
                ESP_LOGW(TAG, "VALVULA TRABADA: ordenada %s, switch dice %s",
                         est.comandada_abierta ? "ABIERTA" : "CERRADA",
                         est.real_abierta ? "ABIERTA" : "CERRADA");
                aviso_dado = true;
            }
        } else {
            inicio_diferencia = 0;                                 // todo bien
            aviso_dado = false;
        }

        esp_task_wdt_reset();                    // sigo viva

        /* 5) publicar el estado en el buzon */
        xQueueOverwrite(mb_actuador, &est);
    }
}
