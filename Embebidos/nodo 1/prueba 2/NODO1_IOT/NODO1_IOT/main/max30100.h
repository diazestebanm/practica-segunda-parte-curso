/**
 * @file max30100.h
 * @brief API pública del sensor MAX30100 usado por el Nodo 1.
 *
 * El MAX30100 se conecta por I2C externo en el conector disponible de la placa:
 * SDA GPIO17, SCL GPIO18, alimentación 3V3 y GND.
 */
#pragma once

#include "esp_err.h"
#include "sensor_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Inicializa I2C externo, verifica PART_ID y configura modo SpO2.
 *
 * @return ESP_OK si el MAX30100 responde correctamente y queda configurado;
 *         código de error ESP-IDF si falla I2C, identificación o registros.
 */
esp_err_t max30100_init(void);

/**
 * @brief Coloca el MAX30100 en shutdown por software.
 *
 * @return ESP_OK si el registro MODE_CONFIG acepta shutdown; error ESP-IDF si
 *         falla la comunicación I2C.
 *
 * @note Usado en el ciclo final para reducir consumo entre ventanas. La lectura
 * vuelve a despertar el sensor y descarta muestras antiguas antes de procesar.
 */
esp_err_t max30100_sleep(void);

/**
 * @brief Devuelve el MAX30100 al modo SpO2.
 *
 * @return ESP_OK si el sensor queda activo en modo SpO2; error ESP-IDF si falla
 *         la comunicación I2C.
 */
esp_err_t max30100_wake(void);

/**
 * @brief Lee una ventana de muestras y actualiza SpO2/BPM dentro de sensor_data_t.
 *
 * @param data Estructura de datos interna del Nodo 1.
 * @return ESP_OK si la ventana se ejecuta aunque la señal aún no sea válida;
 *         ESP_ERR_INVALID_ARG si data es NULL; otro error ESP-IDF si falla I2C.
 */
esp_err_t max30100_read(sensor_data_t *data);

#ifdef __cplusplus
}
#endif
