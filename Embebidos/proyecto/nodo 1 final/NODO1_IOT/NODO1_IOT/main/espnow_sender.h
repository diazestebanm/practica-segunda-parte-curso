/**
 * @file espnow_sender.h
 * @brief API pública para transmisión ESP-NOW del Nodo 1.
 */
#pragma once

#include "esp_err.h"
#include "sensor_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Enciende WiFi STA, inicializa ESP-NOW y registra el peer Nodo 3.
 *
 * @return ESP_OK si la radio queda lista para transmitir.
 *
 * @details
 * Se llama justo antes del envío para mantener WiFi apagado durante la mayor
 * parte del ciclo de 10 s. Esto mejora consumo sin agregar mediciones extra
 * no solicitadas para el Nodo 1.
 */
esp_err_t espnow_init(void);

/**
 * @brief Empaqueta sensor_data_t en paquete de 72 bytes compatible y lo envía.
 *
 * @param data Datos actuales del Nodo 1.
 * @return ESP_OK si el callback ESP-NOW confirma éxito.
 */
esp_err_t espnow_send_data(const sensor_data_t *data);

/**
 * @brief Apaga ESP-NOW y detiene WiFi hasta el siguiente ciclo.
 *
 * @return ESP_OK o primer error producido durante apagado.
 */
esp_err_t espnow_deinit(void);

#ifdef __cplusplus
}
#endif
