#include "emulado.h"
#include "config.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"

#define MS_MUESTRA      PERIODO_A_MS   // el pulso se lee cada 20 ms
#define MARGEN_MV       50             // margen contra el ruido
#define N_INTERVALOS    4
#define MAX_IRREGULAR   1.25f          // el mas largo <= 1.25 x el mas corto
#define EMU_MIN_MS      333            // 180 lpm: mas rapido es ruido

static const char *TAG = "EMULADO";
static adc_oneshot_unit_handle_t adc = NULL;
static adc_cali_handle_t cali = NULL;

/* estado del detector de pulso */
static float    dc = 0;
static bool     arriba = false;
static uint32_t n = 0, ultimo_latido = 0;
static float    intervalos[N_INTERVALOS];
static int      cuenta = 0, idx = 0;

void emulado_init(void)
{
    adc_oneshot_unit_init_cfg_t unidad = { .unit_id = ADC_UNIT_1 };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unidad, &adc));

    adc_oneshot_chan_cfg_t canal = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc, ADC_CANAL_PULSO, &canal));
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc, ADC_CANAL_SPO2,  &canal));
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc, ADC_CANAL_TEMP,  &canal));

    adc_cali_line_fitting_config_t c = {
        .unit_id = ADC_UNIT_1, .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT, .default_vref = 1100
    };
    if (adc_cali_create_scheme_line_fitting(&c, &cali) != ESP_OK) {
        cali = NULL;
        ESP_LOGW(TAG, "sin calibracion: se usara una conversion aproximada");
    }
    ESP_LOGI(TAG, "modo NODO EMULADO: generador en GPIO34, potenciometros en GPIO35 y GPIO32");
}

static int leer_mv(adc_channel_t ch)
{
    int crudo = 0, mv = 0;
    adc_oneshot_read(adc, ch, &crudo);
    if (cali && adc_cali_raw_to_voltage(cali, crudo, &mv) == ESP_OK) return mv;
    return crudo * ADC_MV_MAX / 4095;
}

void emulado_muestrear_pulso(void)
{
    n++;
    float x = leer_mv(ADC_CANAL_PULSO);
    if (dc == 0) dc = x;
    dc += 0.02f * (x - dc);

    if (!arriba && x > dc + MARGEN_MV) {                      // cruzo el promedio subiendo
        arriba = true;
        uint32_t ms = (n - ultimo_latido) * MS_MUESTRA;
        if (ultimo_latido != 0) {
            if (ms < EMU_MIN_MS || ms > PULSO_MAX_MS) {
                cuenta = 0;                                   // muy rapido o muy lento: ruido, empezar de nuevo
            } else {
                intervalos[idx] = ms;
                idx = (idx + 1) % N_INTERVALOS;
                if (cuenta < N_INTERVALOS) cuenta++;
            }
        }
        ultimo_latido = n;                                    // cada subida es candidata a latido
    } else if (arriba && x < dc - MARGEN_MV) {
        arriba = false;
    }

    if (ultimo_latido != 0 && (n - ultimo_latido) * MS_MUESTRA > 3000) {
        cuenta = 0;
    }
}

bool emulado_resultado(float *fc, float *spo2, float *temp)
{
    float mv_spo2 = leer_mv(ADC_CANAL_SPO2);
    float mv_temp = leer_mv(ADC_CANAL_TEMP);
    if (mv_spo2 > ADC_MV_MAX) mv_spo2 = ADC_MV_MAX;
    if (mv_temp > ADC_MV_MAX) mv_temp = ADC_MV_MAX;

    *spo2 = 80.0f + 20.0f * (mv_spo2 / ADC_MV_MAX);
    *temp = 35.0f +  6.0f * (mv_temp / ADC_MV_MAX);

    /* validacion de plausibilidad: 4 latidos y regulares */
    if (cuenta < N_INTERVALOS) { *fc = 0; return false; }
    float suma = 0, mas_corto = intervalos[0], mas_largo = intervalos[0];
    for (int i = 0; i < N_INTERVALOS; i++) {
        suma += intervalos[i];
        if (intervalos[i] < mas_corto) mas_corto = intervalos[i];
        if (intervalos[i] > mas_largo) mas_largo = intervalos[i];
    }
    if (mas_largo > MAX_IRREGULAR * mas_corto) { *fc = 0; return false; }   // latidos irregulares: ruido

    *fc = 60000.0f / (suma / N_INTERVALOS);
    return true;
}
