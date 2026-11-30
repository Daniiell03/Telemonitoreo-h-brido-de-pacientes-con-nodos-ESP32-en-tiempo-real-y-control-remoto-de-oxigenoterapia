#pragma once
#include <stdbool.h>

/* Lee el DHT22. Devuelve true si la lectura fue buena. */
bool dht_leer(float *temp, float *hum);
