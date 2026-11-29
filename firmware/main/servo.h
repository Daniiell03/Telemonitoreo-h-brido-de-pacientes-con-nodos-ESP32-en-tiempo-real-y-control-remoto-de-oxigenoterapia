#pragma once
#include <stdint.h>

/* Menu del servo: lo que otros archivos pueden usar */
void servo_init(void);                    // configura el PWM (LEDC) a 50 Hz
void servo_pulso_us(uint32_t ancho_us);   // mueve el servo: 1000 = cerrada, 2000 = abierta
