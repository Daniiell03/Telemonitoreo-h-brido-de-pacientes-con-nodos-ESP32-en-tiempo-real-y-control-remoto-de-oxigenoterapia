#include "sensor_dht.h"
#include "config.h"
#include "dht.h"            // la libreria esp-idf-lib/dht
#include "esp_log.h"

static const char *TAG = "DHT22";
static bool ultimo_ok = true;   // para avisar solo cuando cambia

bool dht_leer(float *temp, float *hum)
{
    esp_err_t err = dht_read_float_data(DHT_TYPE_AM2301, PIN_DHT, hum, temp);

    if (err != ESP_OK) {
        if (ultimo_ok) {
            ESP_LOGW(TAG, "no responde (%s): se conserva el ultimo valor", esp_err_to_name(err));
        }
        ultimo_ok = false;
        return false;
    }
    if (!ultimo_ok) {
        ESP_LOGI(TAG, "volvio a responder");
    }
    ultimo_ok = true;
    return true;
}
