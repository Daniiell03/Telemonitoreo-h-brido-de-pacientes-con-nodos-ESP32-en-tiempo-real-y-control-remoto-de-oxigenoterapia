#pragma once
#include <stdbool.h>
#include "esp_err.h"

#define OLED_PAGINAS  4       // 32 filas / 8 = 4 franjas

/* IMPORTANTE: quien llame a estas funciones debe tener el mutex mtx_i2c,
   excepto oled_limpiar y oled_texto, que solo escriben en el borrador. */
esp_err_t oled_init(void);                    // agrega la OLED al bus y la enciende
bool      oled_presente(void);                // ¿respondio la pantalla?
void      oled_limpiar(void);                 // borra el borrador (memoria)
void      oled_texto(int fila, const char *txt); // escribe en la fila 0..3 del borrador
bool      oled_enviar_pagina(int pagina);     // copia 1 franja a la pantalla (~3 ms)
