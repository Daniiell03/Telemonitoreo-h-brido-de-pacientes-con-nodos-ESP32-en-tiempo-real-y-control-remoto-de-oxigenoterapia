#include "sensor_dht.h"
#include "config.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* Lectura propia del DHT22: la senal de inicio se hace con interrupciones
   encendidas y solo los ~4 ms de los 40 bits van en seccion critica.
   Asi el tick de FreeRTOS (nucleo 0) no se congela y la tarea A no pierde periodos. */

static const char *TAG = "DHT22";
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static bool ok_anterior = true;

/* Espera a que el pin tenga 'nivel'. Devuelve cuantos us tardo, o -1 si pasa de max_us */
static int esperar_nivel(int nivel, int max_us)
{
    int t = 0;
    while (gpio_get_level(PIN_DHT) != nivel) {
        if (t++ > max_us) return -1;
        esp_rom_delay_us(1);
    }
    return t;
}

static bool leer_bits(uint8_t d[5])
{
    if (esperar_nivel(0, 100) < 0) return false;   // el sensor responde: baja
    if (esperar_nivel(1, 100) < 0) return false;   //   ~80 us bajo
    if (esperar_nivel(0, 100) < 0) return false;   //   ~80 us alto
    for (int i = 0; i < 40; i++) {
        int bajo = esperar_nivel(1, 100);          // ~50 us bajo antes de cada bit
        int alto = esperar_nivel(0, 120);          // 27 us = 0 | 70 us = 1
        if (bajo < 0 || alto < 0) return false;
        d[i / 8] <<= 1;
        if (alto > bajo) d[i / 8] |= 1;
    }
    return true;
}

bool dht_leer(float *temp, float *hum)
{
    uint8_t d[5] = { 0 };

    gpio_set_direction(PIN_DHT, GPIO_MODE_INPUT_OUTPUT_OD);
    gpio_set_pull_mode(PIN_DHT, GPIO_PULLUP_ONLY);

    gpio_set_level(PIN_DHT, 0);          // 1) senal de inicio (interrupciones encendidas)
    esp_rom_delay_us(1200);
    gpio_set_level(PIN_DHT, 1);          //    soltar la linea

    taskENTER_CRITICAL(&mux);            // 2) solo los 40 bits sin interrupciones
    bool ok = leer_bits(d);
    taskEXIT_CRITICAL(&mux);

    if (ok && d[4] != (uint8_t)(d[0] + d[1] + d[2] + d[3])) ok = false;   // 3) checksum

    if (ok != ok_anterior) {
        if (ok) ESP_LOGI(TAG, "volvio a responder");
        else    ESP_LOGW(TAG, "no responde: se conserva el ultimo valor");
        ok_anterior = ok;
    }
    if (!ok) return false;

    *hum  = ((d[0] << 8) | d[1]) / 10.0f;
    *temp = (((d[2] & 0x7F) << 8) | d[3]) / 10.0f;
    if (d[2] & 0x80) *temp = -*temp;     // bit alto = temperatura negativa
    return true;
}
