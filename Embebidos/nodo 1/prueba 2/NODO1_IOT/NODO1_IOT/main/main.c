/**
 * @file main.c
 * @brief Punto de entrada del Nodo 1 — versión final sin medición de batería.
 *
 * Funcionalidad conservada del requerimiento:
 * - Lee QMI8658: acelerómetro y giroscopio en X/Y/Z.
 * - Lee MAX30100: SpO2 y BPM.
 * - Actualiza pantalla cada 10 s sin dejarla encendida todo el tiempo.
 * - Envía datos por ESP-NOW al Nodo 3 cada 10 s.
 *
 * Correcciones importantes:
 * - No calcula MOV ALTO/BAJO en Nodo 1 porque el requerimiento asigna alertas
 *   y evaluación de movimiento al Nodo 3.
 * - No mide batería ni reserva pines para mediciones externas adicionales.
 * - Mantiene paquete ESP-NOW de 72 bytes compatible con Nodo 2/Nodo 3.
 * - Corrige MAC/canal del Nodo 3: 48:CA:43:3C:55:EC, canal 6.
 * - Enciende la radio solo para transmitir y la apaga después.
 * - Apaga visualmente la LCD durante adquisición y espera; solo la muestra con
 *   datos frescos durante una ventana corta.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_err.h"

#include "imu_qmi8658.h"
#include "max30100.h"
#include "display_lcd.h"
#include "espnow_sender.h"
#include "power_manager.h"
#include "sensor_data.h"

static const char *TAG = "MAIN";

#define CICLO_MS              10000U  /**< Requisito: ciclo de medición/envío cada 10 s. */
#define DISPLAY_VISIBLE_MS     3000U  /**< Ventana de lectura humana con datos frescos. */
#define MAIN_TASK_STACK        8192U  /**< Stack suficiente para logs, cálculo MAX30100 y dibujo LCD. */
#define MAIN_TASK_PRIO            5U  /**< Prioridad media: sensores/pantalla/envío sin bloquear tareas críticas WiFi. */

static bool s_imu_ok = false;
static bool s_max_ok = false;

/**
 * @brief Inicializa NVS de forma segura.
 *
 * Qué hace: prepara NVS, necesaria para WiFi/ESP-NOW.
 * Por qué se implementó así: si NVS está llena o fue creada con otra versión,
 * se borra y se reinicia sin dejar el equipo bloqueado.
 * Cómo contribuye a eficiencia: no ahorra energía directamente, pero evita
 * reinicios/ciclos fallidos que gastarían más energía durante pruebas.
 */
static esp_err_t init_nvs_safe(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    return ret;
}

/**
 * @brief Registra el resultado de inicialización sin abortar el firmware.
 *
 * @param name Nombre legible del módulo.
 * @param err Resultado de inicialización.
 * @return true si el módulo quedó disponible; false si falló.
 */
static bool init_report(const char *name, esp_err_t err)
{
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "%s inicializado OK", name);
        return true;
    }

    ESP_LOGW(TAG, "%s NO inicializó: %s. El Nodo 1 sigue operativo en modo degradado.",
             name, esp_err_to_name(err));
    return false;
}

/**
 * @brief Lee todos los sensores disponibles del Nodo 1.
 *
 * @param datos Estructura interna donde se guardan las mediciones.
 *
 * @details
 * La pantalla permanece apagada visualmente mientras se adquieren datos. Esto
 * cumple la idea de duty-cycle: el usuario ve datos frescos, no una pantalla
 * encendida con valores viejos.
 */
static void adquirir_datos(sensor_data_t *datos)
{
    if (datos == NULL) {
        return;
    }

    if (s_imu_ok) {
        esp_err_t e = imu_tomar_ventana(datos);
        if (e != ESP_OK) {
            ESP_LOGW(TAG, "Lectura IMU falló: %s", esp_err_to_name(e));
        }
    }

    if (s_max_ok) {
        esp_err_t e = max30100_read(datos);
        if (e != ESP_OK) {
            ESP_LOGW(TAG, "Lectura MAX30100 falló: %s", esp_err_to_name(e));
        }
    }
}

/**
 * @brief Enciende radio, envía por ESP-NOW y apaga radio al finalizar.
 *
 * @param datos Datos listos para transmitir.
 * @return ESP_OK si el envío fue confirmado; error si falló.
 */
static esp_err_t transmitir_datos(const sensor_data_t *datos)
{
    esp_err_t err = espnow_init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "No se pudo encender ESP-NOW: %s", esp_err_to_name(err));
        return err;
    }

    err = espnow_send_data(datos);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Paquete no confirmado: %s", esp_err_to_name(err));
    }

    esp_err_t off = espnow_deinit();
    if (off != ESP_OK) {
        ESP_LOGW(TAG, "No se pudo apagar completamente radio: %s", esp_err_to_name(off));
    }

    return err;
}

/**
 * @brief Tarea principal periódica del Nodo 1.
 */
static void task_nodo1(void *pv)
{
    (void)pv;

    sensor_data_t datos = {0};
    uint32_t ciclo = 0;

    TickType_t last_wake = xTaskGetTickCount();
    const TickType_t period_ticks = pdMS_TO_TICKS(CICLO_MS);

    ESP_LOGI(TAG,
             "Tarea Nodo1 iniciada. Ciclo=%lu ms, pantalla visible=%lu ms, radio bajo demanda.",
             (unsigned long)CICLO_MS,
             (unsigned long)DISPLAY_VISIBLE_MS);

    while (1) {
        ciclo++;
        TickType_t ciclo_inicio = xTaskGetTickCount();

        /*
         * Ahorro de pantalla: antes de leer sensores se apaga backlight y se
         * manda DISPOFF. No se destruye SPI ni se reinicializa la LCD, evitando
         * parpadeos fuertes.
         */
        display_power_off();
        ESP_LOGI(TAG, "Ciclo %lu: adquisición con pantalla apagada", (unsigned long)ciclo);

        adquirir_datos(&datos);

        /* La pantalla se enciende solo cuando ya existen datos nuevos. */
        display_power_on();
        display_show_data(&datos);

        esp_err_t tx = transmitir_datos(&datos);
        display_show_status((tx == ESP_OK) ? "TX OK" : "TX FALLO", "IMU + MAX30100");

        /*
         * Se garantiza una ventana legible para el operario. Si el ciclo ya va
         * muy largo, no se fuerza espera adicional para no romper los 10 s.
         */
        TickType_t visible_inicio = xTaskGetTickCount();
        while ((xTaskGetTickCount() - visible_inicio) < pdMS_TO_TICKS(DISPLAY_VISIBLE_MS)) {
            TickType_t elapsed = xTaskGetTickCount() - ciclo_inicio;
            if (elapsed >= period_ticks) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(50));
        }

        display_power_off();

        TickType_t elapsed = xTaskGetTickCount() - ciclo_inicio;
        ESP_LOGI(TAG, "Ciclo activo=%lu ms; esperando hasta completar %lu ms",
                 (unsigned long)(elapsed * portTICK_PERIOD_MS),
                 (unsigned long)CICLO_MS);

        /*
         * vTaskDelayUntil evita polling activo y mantiene el período de 10 s.
         * Esto se alinea con FreeRTOS: la tarea queda bloqueada y el scheduler
         * puede dejar el sistema en reposo cuando no hay trabajo pendiente.
         */
        vTaskDelayUntil(&last_wake, period_ticks);
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== NODO1_IOT FINAL — pantalla duty-cycle + ESP-NOW compatible ===");

    esp_err_t nvs = init_nvs_safe();
    if (nvs != ESP_OK) {
        ESP_LOGW(TAG, "NVS falló: %s. ESP-NOW puede no operar.", esp_err_to_name(nvs));
    }

    (void)power_manager_init();

    s_imu_ok = init_report("QMI8658", imu_init());
    s_max_ok = init_report("MAX30100", max30100_init());

    esp_err_t disp = display_init();
    if (disp != ESP_OK) {
        ESP_LOGE(TAG, "LCD no inicializó: %s. El nodo seguirá midiendo/enviando.", esp_err_to_name(disp));
    } else {
        display_power_on();
        display_show_status("NODO1 LISTO", "CICLO 10s");
        vTaskDelay(pdMS_TO_TICKS(1200));
        display_power_off();
    }

    BaseType_t ok = xTaskCreate(task_nodo1, "task_nodo1", MAIN_TASK_STACK, NULL, MAIN_TASK_PRIO, NULL);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "No se pudo crear task_nodo1");
        if (disp == ESP_OK) {
            display_power_on();
            display_show_status("TASK ERROR", "REVISA RAM");
        }
    }
}
