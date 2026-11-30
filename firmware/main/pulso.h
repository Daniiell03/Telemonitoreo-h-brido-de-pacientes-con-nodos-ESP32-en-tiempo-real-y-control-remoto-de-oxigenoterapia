#pragma once
#include <stdbool.h>
#include <stdint.h>

void pulso_agregar(uint32_t rojo, uint32_t ir);   // 1 muestra (cada 10 ms)
bool pulso_hay_dedo(void);
bool pulso_resultado(float *fc, float *spo2);     // true si los valores son validos
