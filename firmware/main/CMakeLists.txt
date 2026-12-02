idf_component_register(SRCS "telemonitoreo.c"
                            "servo.c"
                            "i2c_bus.c"
                            "oled.c"
                            "sensor_dht.c"
                            "sensor_max30102.c"
                            "pulso.c"
                            "emulado.c"
                            "tarea_a_muestreo.c"
                            "tarea_b_control.c"
                            "tarea_c_comunic.c"
                            "tarea_d_pantalla.c"
                            "tarea_e_supervisor.c"
                            "tarea_ambiente.c"
                            "consola_prueba.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_wifi mqtt nvs_flash esp_netif esp_event
                                     esp_adc esp_driver_gpio esp_driver_ledc
                                     esp_driver_i2c esp_timer)