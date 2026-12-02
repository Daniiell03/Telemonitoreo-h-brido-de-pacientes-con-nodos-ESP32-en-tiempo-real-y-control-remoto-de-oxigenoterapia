#include "pulso.h"
#include "config.h"

#define ALFA_DC      0.02f    // promedio lento: el "nivel del mar"
#define ALFA_AC      0.30f    // suavizado de la "ola"
#define N_INTERVALOS 4        // FC = promedio de los ultimos 4 latidos
#define MIN_LATIDOS  3        // intervalos minimos antes de mostrar FC
#define MARGEN_SALTO 0.30f    // se acepta +-30 % del promedio
#define MAX_RECHAZOS 3        // 3 raros seguidos = cambio real de ritmo

static uint32_t n = 0;                       // contador de muestras (1 = 10 ms)
static bool  dedo = false;
static float dc_ir = 0, dc_rojo = 0;         // nivel del mar
static float ola = 0, ola_anterior = 0;      // ola IR suavizada
static float max_ir, min_ir, max_rojo, min_rojo;   // alto y bajo de la ola actual
static uint32_t ultimo_latido = 0;
static float intervalos[N_INTERVALOS];
static int   cuenta = 0, idx = 0;
static int   rechazos = 0;                 // intervalos raros seguidos
static float fc = 0, spo2 = 0;

static void reiniciar(void)
{
    dc_ir = dc_rojo = 0;
    ola = ola_anterior = 0;
    ultimo_latido = 0;
    cuenta = idx = rechazos = 0;
    fc = spo2 = 0;
}

void pulso_agregar(uint32_t rojo, uint32_t ir)
{
    n++;

    /* 1) hay dedo? */
    if (ir < UMBRAL_DEDO_IR) {
        if (dedo) reiniciar();
        dedo = false;
        return;
    }
    dedo = true;

    /* 2) nivel del mar (DC): promedio lento */
    if (dc_ir == 0) { dc_ir = ir; dc_rojo = rojo; }
    dc_ir   += ALFA_DC * (ir   - dc_ir);
    dc_rojo += ALFA_DC * (rojo - dc_rojo);

    /* 3) la ola (AC) y su alto/bajo dentro del latido */
    float ac_ir   = ir   - dc_ir;
    float ac_rojo = rojo - dc_rojo;
    ola = (1 - ALFA_AC) * ola + ALFA_AC * ac_ir;

    if (ac_ir   > max_ir)   max_ir   = ac_ir;
    if (ac_ir   < min_ir)   min_ir   = ac_ir;
    if (ac_rojo > max_rojo) max_rojo = ac_rojo;
    if (ac_rojo < min_rojo) min_rojo = ac_rojo;

    /* 4) latido: la ola cruza el cero bajando (y pasaron al menos 300 ms) */
    uint32_t ms_desde_ultimo = (n - ultimo_latido) * PULSO_MS_MUESTRA;
    if (ola_anterior > 0 && ola <= 0 && ms_desde_ultimo >= PULSO_MIN_MS) {
        if (ultimo_latido != 0 && ms_desde_ultimo <= PULSO_MAX_MS) {
            /* 5a) filtro de saltos: comparar con el promedio actual */
            float prom = 0;
            for (int i = 0; i < cuenta; i++) prom += intervalos[i];
            if (cuenta > 0) prom /= cuenta;

            bool raro = (cuenta >= 2) &&
                        (ms_desde_ultimo < (1 - MARGEN_SALTO) * prom ||
                         ms_desde_ultimo > (1 + MARGEN_SALTO) * prom);

            if (raro) {
                rechazos++;                                  // uno raro mas, seguido
                if (rechazos >= MAX_RECHAZOS) {              // 3 seguidos: cambio real de ritmo
                    cuenta = idx = 0; rechazos = 0;          //   empezar la lista de nuevo
                }
            } else {
                rechazos = 0;
                intervalos[idx] = ms_desde_ultimo;           // 5b) guardar y calcular FC
                idx = (idx + 1) % N_INTERVALOS;
                if (cuenta < N_INTERVALOS) cuenta++;
                float suma = 0;
                for (int i = 0; i < cuenta; i++) suma += intervalos[i];
                fc = 60000.0f / (suma / cuenta);

                /* 5c) SpO2: solo con latidos normales */
                float pp_ir = max_ir - min_ir, pp_rojo = max_rojo - min_rojo;
                if (pp_ir > 0 && dc_ir > 0 && dc_rojo > 0) {
                    float R = (pp_rojo / dc_rojo) / (pp_ir / dc_ir);
                    float s = 110.0f - 25.0f * R;                 // formula empirica
                    if (s > 100) s = 100;
                    if (s < 70)  s = 70;
                    spo2 = (spo2 == 0) ? s : 0.8f * spo2 + 0.2f * s;   // suavizar
                }
            }
        }
        ultimo_latido = n;
        max_ir = min_ir = max_rojo = min_rojo = 0;   // empezar la ola siguiente
    }
    ola_anterior = ola;

    /* sin latidos por 3 s: los valores ya no son confiables */
    if (ultimo_latido != 0 && (n - ultimo_latido) * PULSO_MS_MUESTRA > 3000) {
        cuenta = 0;
    }
}

bool pulso_hay_dedo(void)
{
    return dedo;
}

bool pulso_resultado(float *fc_out, float *spo2_out)
{
    if (!dedo || cuenta < MIN_LATIDOS || spo2 == 0) return false;
    *fc_out = fc;
    *spo2_out = spo2;
    return true;
}
