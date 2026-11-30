#include "sensor_max30102.h"
#include "config.h"
#include "i2c_bus.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* Registros (hoja de datos del MAX30102) */
#define REG_FIFO_WR_PTR   0x04   // donde escribe el sensor
#define REG_OVF_COUNTER   0x05
#define REG_FIFO_RD_PTR   0x06   // donde leemos nosotros
#define REG_FIFO_DATA     0x07
#define REG_FIFO_CONFIG   0x08
#define REG_MODE_CONFIG   0x09
#define REG_SPO2_CONFIG   0x0A
#define REG_LED1_PA       0x0C   // corriente del LED rojo
#define REG_LED2_PA       0x0D   // corriente del LED infrarrojo
#define REG_PART_ID       0xFF   // identificacion: debe valer 0x15

#define MAX_LOTE          8      // muestras maximas por lectura

static const char *TAG = "MAX30102";
static i2c_master_dev_handle_t dev = NULL;
static bool presente = false;

static esp_err_t escribir(uint8_t reg, uint8_t valor)
{
    uint8_t tx[2] = { reg, valor };
    return i2c_master_transmit(dev, tx, 2, I2C_TIMEOUT_MS);
}

static esp_err_t leer(uint8_t reg, uint8_t *buf, size_t n)
{
    return i2c_master_transmit_receive(dev, &reg, 1, buf, n, I2C_TIMEOUT_MS);
}

esp_err_t max30102_init(void)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = I2C_DIR_MAX30102,
        .scl_speed_hz    = I2C_FREQ_HZ,
    };
    esp_err_t err = i2c_master_bus_add_device(i2c_bus_handle(), &cfg, &dev);
    if (err != ESP_OK) return err;

    uint8_t id = 0;
    if (leer(REG_PART_ID, &id, 1) != ESP_OK || id != 0x15) {
        presente = false;
        ESP_LOGW(TAG, "no responde: se usara la simulacion");
        return ESP_ERR_NOT_FOUND;
    }

    escribir(REG_MODE_CONFIG, 0x40);       // reinicio
    vTaskDelay(pdMS_TO_TICKS(10));
    escribir(REG_FIFO_CONFIG, 0x10);       // sin promediar, FIFO circular
    escribir(REG_SPO2_CONFIG, 0x27);       // rango 4096 nA | 100 muestras/s | pulso 411 us (18 bits)
    escribir(REG_LED1_PA, 0x24);           // LED rojo ~7 mA
    escribir(REG_LED2_PA, 0x24);           // LED IR   ~7 mA
    escribir(REG_FIFO_WR_PTR, 0);          // vaciar la FIFO
    escribir(REG_OVF_COUNTER, 0);
    escribir(REG_FIFO_RD_PTR, 0);
    escribir(REG_MODE_CONFIG, 0x03);       // modo SpO2: rojo + IR

    presente = true;
    ESP_LOGI(TAG, "listo (PART_ID 0x15, 100 muestras/s)");
    return ESP_OK;
}

bool max30102_presente(void)
{
    return presente;
}

int max30102_leer_fifo(uint32_t *rojo, uint32_t *ir, int max_muestras)
{
    if (!presente) return 0;

    uint8_t ptr[3];                                  // WR_PTR, OVF, RD_PTR (seguidos)
    if (leer(REG_FIFO_WR_PTR, ptr, 3) != ESP_OK) return 0;

    int n = (ptr[0] - ptr[2]) & 0x1F;                // cartas nuevas en el buzon
    if (n > max_muestras) n = max_muestras;
    if (n > MAX_LOTE)     n = MAX_LOTE;
    if (n == 0) return 0;

    uint8_t datos[6 * MAX_LOTE];                     // 6 bytes por muestra: 3 rojo + 3 IR
    if (leer(REG_FIFO_DATA, datos, 6 * n) != ESP_OK) return 0;

    for (int i = 0; i < n; i++) {
        uint8_t *d = &datos[6 * i];
        rojo[i] = (((uint32_t)d[0] << 16) | ((uint32_t)d[1] << 8) | d[2]) & 0x3FFFF;   // 18 bits
        ir[i]   = (((uint32_t)d[3] << 16) | ((uint32_t)d[4] << 8) | d[5]) & 0x3FFFF;
    }
    return n;
}
