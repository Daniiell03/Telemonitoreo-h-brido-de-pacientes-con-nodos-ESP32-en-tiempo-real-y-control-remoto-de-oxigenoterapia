#pragma once
#include "esp_err.h"
#include "driver/i2c_master.h"

esp_err_t i2c_bus_init(void);                  // enciende el bus I2C
i2c_master_bus_handle_t i2c_bus_handle(void);  // para agregar dispositivos
void i2c_bus_escanear(void);                   // busca dispositivos conectados
