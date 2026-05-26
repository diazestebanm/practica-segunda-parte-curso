/**
 * @file display_lcd.h
 * @brief Interfaz pública del módulo de pantalla/backlight del Nodo 1.
 *
 * Este archivo declara únicamente las funciones que otros módulos pueden usar.
 * La implementación específica del controlador GC9A01, SPI y LEDC queda en
 * display_lcd.c. Mantener esta separación facilita documentación, pruebas y
 * futuras mejoras de interfaz gráfica.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "sensor_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Inicializa la pantalla GC9A01 y el PWM del backlight.
 *
 * @return ESP_OK si la pantalla y el canal LEDC quedan configurados.
 */
esp_err_t display_init(void);

/**
 * @brief Presenta/loguea los datos actuales del Nodo 1.
 *
 * @param data Puntero a la estructura interna con IMU, SpO2 y BPM.
 *
 * @note Esta versión dibuja texto real en la LCD y conserva el log serial
 * como evidencia de prueba. No depende de LVGL ni de TFT_eSPI.
 */
void display_show_data(const sensor_data_t *data);

/**
 * @brief Muestra un mensaje corto de estado sin borrar el tablero principal.
 *
 * @param line1 Primera línea de estado, puede ser NULL.
 * @param line2 Segunda línea de estado, puede ser NULL.
 */
void display_show_status(const char *line1, const char *line2);

/**
 * @brief Enciende o atenúa el backlight con niveles seguros predefinidos.
 *
 * @param on true para brillo activo, false para brillo tenue.
 */
void display_set_backlight(bool on);

/**
 * @brief Define manualmente el brillo del backlight en porcentaje.
 *
 * @param percent Porcentaje 0-100. Valores mayores se saturan a 100.
 */
void display_set_backlight_level(uint8_t percent);

/**
 * @brief Activa visualmente la pantalla para presentar datos recientes.
 *
 * @details
 * Qué hace: envía el comando DISPLAY ON al controlador GC9A01A si la
 * pantalla estaba apagada y deja listo el backlight para que el usuario lea
 * la información.
 *
 * Por qué se implementó así: el requerimiento exige presentar los datos en
 * pantalla cada 10 s, pero no exige mantener el backlight encendido todo el
 * tiempo. Por eso se despierta la pantalla únicamente cuando hay datos nuevos.
 *
 * Cómo contribuye a eficiencia energética: reduce el tiempo con backlight
 * encendido, que es una de las cargas más costosas de una LCD pequeña.
 */
void display_power_on(void);

/**
 * @brief Apaga visualmente la pantalla entre actualizaciones de datos.
 *
 * @details
 * Qué hace: baja el backlight a 0 % y envía DISPLAY OFF al controlador GC9A01A.
 * No destruye el bus SPI ni borra la memoria gráfica, así que el próximo
 * encendido es rápido y no requiere reinicializar todo el panel.
 *
 * Por qué se implementó así: apagar completamente y reinicializar la LCD en
 * cada ciclo produce más latencia y riesgo de parpadeo. DISPLAY OFF +
 * backlight 0 % es un punto intermedio más estable para un ciclo de 10 s.
 *
 * Cómo contribuye a eficiencia energética: evita consumo continuo del
 * backlight mientras el nodo está leyendo sensores y esperando la siguiente
 * actualización visible.
 */
void display_power_off(void);

/**
 * @brief Indica si la pantalla está actualmente visible.
 *
 * @return true si el panel está en DISPLAY ON; false si está apagado
 * visualmente mediante DISPLAY OFF/backlight 0 %.
 */
bool display_is_visible(void);

#ifdef __cplusplus
}
#endif
