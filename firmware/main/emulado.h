#pragma once
#include <stdbool.h>

void emulado_init(void);                                   // ADC + calibracion
void emulado_muestrear_pulso(void);                        // cada 20 ms
bool emulado_resultado(float *fc, float *spo2, float *temp);  // cada 1 s; true si la FC es valida
