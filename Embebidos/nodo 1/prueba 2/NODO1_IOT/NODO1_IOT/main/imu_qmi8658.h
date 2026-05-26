/**
 * @file imu_qmi8658.h
 * @brief API pública del driver QMI8658 integrado en la placa Waveshare.
 */
#pragma once

#include "esp_err.h"
#include "sensor_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Inicializa el bus I2C interno y configura la IMU QMI8658.
 *
 * @return ESP_OK si la IMU responde correctamente y queda configurada; código
 *         de error ESP-IDF si falla I2C, WHO_AM_I o la configuración.
 */
esp_err_t imu_init(void);

/**
 * @brief Toma una ventana de muestras de acelerómetro y giroscopio.
 *
 * @param data Estructura donde se guardan únicamente los promedios de los seis
 *             ejes solicitados por el requerimiento.
 * @return ESP_OK si se obtuvo al menos una muestra válida; ESP_ERR_INVALID_ARG
 *         si data es NULL; ESP_FAIL u otro error ESP-IDF si falla la IMU.
 */
esp_err_t imu_tomar_ventana(sensor_data_t *data);

/**
 * @brief Deshabilita acelerómetro y giroscopio entre ventanas para ahorrar energía.
 *
 * @return ESP_OK si el registro de control se escribió correctamente; error
 *         ESP-IDF si falla la comunicación I2C.
 */
esp_err_t imu_sleep(void);

/**
 * @brief Habilita acelerómetro y giroscopio antes de una ventana de adquisición.
 *
 * @return ESP_OK si la IMU queda activa; error ESP-IDF si falla la comunicación
 *         I2C con el QMI8658.
 */
esp_err_t imu_wake(void);

#ifdef __cplusplus
}
#endif
