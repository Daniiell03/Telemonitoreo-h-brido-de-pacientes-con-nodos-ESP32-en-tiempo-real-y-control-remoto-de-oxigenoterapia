#include "i2c_bus.h"
#include "comun.h"
#include "config.h"
#include "esp_log.h"

static const char *TAG = "I2C";
static i2c_master_bus_handle_t bus = NULL;

esp_err_t i2c_bus_init(void)
{
    i2c_master_bus_config_t cfg = {
        .i2c_port          = I2C_NUM_0,
        .sda_io_num        = PIN_I2C_SDA,
        .scl_io_num        = PIN_I2C_SCL,
        .clk_source        = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,   // ayuda si el modulo no trae pull-ups
    };
    return i2c_new_master_bus(&cfg, &bus);
}

i2c_master_bus_handle_t i2c_bus_handle(void)
{
    return bus;
}

static const char *nombre(uint8_t dir)
{
    if (dir == I2C_DIR_OLED)     return " (OLED)";
    if (dir == I2C_DIR_MAX30102) return " (MAX30102)";
    return "";
}

void i2c_bus_escanear(void)
{
    int encontrados = 0;
    ESP_LOGI(TAG, "escaneando direcciones 0x08 a 0x77...");

    xSemaphoreTake(mtx_i2c, portMAX_DELAY);            // pedir el microfono
    for (uint8_t dir = 0x08; dir < 0x78; dir++) {      // tocar cada puerta
        if (i2c_master_probe(bus, dir, I2C_TIMEOUT_MS) == ESP_OK) {
            ESP_LOGI(TAG, "dispositivo en 0x%02X%s", dir, nombre(dir));
            encontrados++;
        }
    }
    xSemaphoreGive(mtx_i2c);                           // devolver el microfono

    if (encontrados == 0) {
        ESP_LOGW(TAG, "no se encontro ningun dispositivo (revisa conexiones)");
    }
}
