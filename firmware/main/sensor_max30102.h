#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Quien llame debe tener el mutex mtx_i2c */
esp_err_t max30102_init(void);          // comprueba el chip y lo configura
bool      max30102_presente(void);
int       max30102_leer_fifo(uint32_t *rojo, uint32_t *ir, int max_muestras);  // devuelve cuantas leyo
