/**
 * @file power_manager.h
 * @brief Política de gestión energética del Nodo 1.
 *
 * Este módulo centraliza las decisiones de potencia del firmware para que el
 * resto del proyecto no mezcle adquisición de datos con configuración de bajo
 * consumo. La idea viene de dos criterios: (1) en clase se trabajó FreeRTOS
 * como mecanismo para bloquear tareas cuando no hay trabajo pendiente, y (2)
 * ESP-IDF ofrece DFS y light sleep mediante su Power Management API.
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Configura Dynamic Frequency Scaling (DFS) de ESP-IDF.
 *
 * @return ESP_OK si la política de potencia queda aplicada o si el perfil fue
 *         omitido de forma segura por configuración.
 *
 * @details
 * - Qué hace: permite que la CPU trabaje a menor frecuencia cuando las tareas
 *   están bloqueadas y no hay carga real de procesamiento.
 * - Por qué se implementó así: el Nodo 1 tiene un ciclo de 10 s; gran parte del
 *   tiempo queda esperando. FreeRTOS y DFS permiten aprovechar esos tiempos
 *   muertos sin cambiar el flujo del programa.
 * - Cómo ahorra energía: al reducir frecuencia de CPU/APB en reposo, disminuye
 *   consumo dinámico sin apagar la LCD ni reiniciar sensores.
 */
esp_err_t power_manager_init(void);

/**
 * @brief Entra en light sleep manual durante un tiempo fijo.
 *
 * @param sleep_ms Tiempo de sueño en milisegundos.
 *
 * @details
 * Esta función se deja disponible para pruebas controladas de consumo, pero la
 * tarea principal no la usa por defecto porque el requerimiento exige presentar
 * datos en pantalla de forma estable y enviar cada 10 s. En el flujo normal se
 * prefiere vTaskDelayUntil(), dejando que ESP-IDF/FreeRTOS administren espera.
 */
void power_light_sleep_ms(uint32_t sleep_ms);

#ifdef __cplusplus
}
#endif
