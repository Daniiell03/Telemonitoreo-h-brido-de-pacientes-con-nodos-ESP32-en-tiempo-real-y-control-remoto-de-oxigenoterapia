#include <string.h>
#include "oled.h"
#include "config.h"
#include "i2c_bus.h"
#include "fuente5x7.h"
#include "esp_log.h"

#define OLED_ANCHO   128
#define CTRL_CMD     0x00     // el byte siguiente son comandos
#define CTRL_DATOS   0x40     // el byte siguiente son puntos de la pantalla

static const char *TAG = "OLED";
static i2c_master_dev_handle_t dev = NULL;
static uint8_t borrador[OLED_PAGINAS][OLED_ANCHO];   // el "borrador" en memoria
static bool presente = false;

static esp_err_t enviar_comandos(const uint8_t *cmds, size_t n)
{
    uint8_t tx[32];
    tx[0] = CTRL_CMD;
    memcpy(&tx[1], cmds, n);
    return i2c_master_transmit(dev, tx, n + 1, I2C_TIMEOUT_MS);
}

esp_err_t oled_init(void)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = I2C_DIR_OLED,
        .scl_speed_hz    = I2C_FREQ_HZ,
    };
    esp_err_t err = i2c_master_bus_add_device(i2c_bus_handle(), &cfg, &dev);
    if (err != ESP_OK) return err;

    static const uint8_t encendido[] = {   // secuencia de la hoja de datos SSD1306
        0xAE,         // pantalla apagada mientras se configura
        0xD5, 0x80,   // reloj interno
        0xA8, 0x1F,   // 32 filas
        0xD3, 0x00,   // sin desplazamiento vertical
        0x40,         // empezar en la fila 0
        0x8D, 0x14,   // encender la bomba de carga (genera el voltaje del panel)
        0x20, 0x00,   // direccionamiento horizontal
        0xA1, 0xC8,   // orientacion (no espejada)
        0xDA, 0x02,   // conexion de pines para 128x32
        0x81, 0x8F,   // contraste
        0xD9, 0xF1,   // precarga
        0xDB, 0x40,   // nivel VCOMH
        0xA4, 0xA6,   // mostrar la memoria, modo normal (no invertido)
        0xAF          // pantalla encendida
    };
    err = enviar_comandos(encendido, sizeof(encendido));
    presente = (err == ESP_OK);
    if (!presente) {
        ESP_LOGW(TAG, "no responde en 0x%02X: se seguira sin pantalla", I2C_DIR_OLED);
    }
    oled_limpiar();
    return err;
}

bool oled_presente(void)
{
    return presente;
}

void oled_limpiar(void)
{
    memset(borrador, 0, sizeof(borrador));
}

void oled_texto(int fila, const char *txt)
{
    if (fila < 0 || fila >= OLED_PAGINAS) return;
    memset(borrador[fila], 0, OLED_ANCHO);            // limpiar esa fila

    for (int i = 0; txt[i] != '\0' && i < OLED_ANCHO / 6; i++) {   // 21 letras max
        char c = txt[i];
        if (c < 32 || c > 126) c = '?';                // caracter desconocido
        memcpy(&borrador[fila][i * 6], FUENTE_5X7[c - 32], 5);   // 5 columnas + 1 vacia
    }
}

bool oled_enviar_pagina(int pagina)
{
    if (!presente || pagina < 0 || pagina >= OLED_PAGINAS) return false;

    /* 1) decir a la pantalla DONDE vamos a escribir: columnas 0-127, franja "pagina" */
    const uint8_t donde[] = { 0x21, 0, OLED_ANCHO - 1, 0x22, pagina, pagina };
    if (enviar_comandos(donde, sizeof(donde)) != ESP_OK) return false;

    /* 2) mandar los 128 bytes de esa franja */
    uint8_t tx[1 + OLED_ANCHO];
    tx[0] = CTRL_DATOS;
    memcpy(&tx[1], borrador[pagina], OLED_ANCHO);
    return i2c_master_transmit(dev, tx, sizeof(tx), I2C_TIMEOUT_MS) == ESP_OK;
}
