/**
 * @file power_manager.c
 * @brief Implementación de bajo consumo balanceado para Nodo 1.
 *
 * Diagnóstico aplicado:
 * - La versión anterior dejó la administración de potencia completamente
 *   desactivada para depurar la LCD. Eso fue correcto para encontrar el error,
 *   pero no es ideal para un nodo alimentado por batería.
 * - No se fuerza deep sleep porque reiniciaría el flujo y complicaría la
 *   obligación de mostrar datos y enviar por ESP-NOW cada 10 s.
 * - No se fuerza light sleep manual en cada ciclo porque ya se observó que las
 *   estrategias agresivas producían parpadeo o sensación de bloqueo.
 *
 * Política final:
 * - DFS activo cuando CONFIG_PM_ENABLE está disponible.
 * - Automatic light sleep queda documentado y controlado por macro. Por defecto
 *   se deja en 0 para priorizar estabilidad visual de la GC9A01A y ESP-NOW.
 * - Los tiempos muertos se generan con vTaskDelayUntil() en main.c, tal como se
 *   trabaja en FreeRTOS: la tarea se bloquea y no hace polling activo.
 */
#include "power_manager.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_sleep.h"

#if CONFIG_PM_ENABLE
#include "esp_pm.h"
#endif

static const char *TAG = "POWER";

/**
 * @brief Habilita o no automatic light sleep.
 *
 * Valor 0 por defecto: evita que el sistema duerma automáticamente mientras se
 * valida la pantalla circular y ESP-NOW. Si el montaje ya está estable y se va
 * a medir consumo con multímetro, se puede cambiar a 1 y recompilar.
 */
#define NODO1_ENABLE_AUTO_LIGHT_SLEEP 0

/** @brief Frecuencia mínima segura para mantener I2C/SPI/WiFi operando estable. */
#define NODO1_CPU_MIN_MHZ 40

/** @brief Frecuencia máxima suficiente para dibujar LCD, procesar MAX30100 y enviar ESP-NOW. */
#define NODO1_CPU_MAX_MHZ 160

esp_err_t power_manager_init(void)
{
#if CONFIG_PM_ENABLE
    esp_pm_config_t pm_config = {
        .max_freq_mhz = NODO1_CPU_MAX_MHZ,
        .min_freq_mhz = NODO1_CPU_MIN_MHZ,
        .light_sleep_enable = NODO1_ENABLE_AUTO_LIGHT_SLEEP,
    };

    esp_err_t err = esp_pm_configure(&pm_config);
    if (err == ESP_OK) {
        ESP_LOGI(TAG,
                 "PM aplicado: DFS %d-%d MHz, auto light sleep=%s",
                 NODO1_CPU_MIN_MHZ,
                 NODO1_CPU_MAX_MHZ,
                 NODO1_ENABLE_AUTO_LIGHT_SLEEP ? "ON" : "OFF");
        return ESP_OK;
    }

    ESP_LOGW(TAG,
             "esp_pm_configure no aplicado (%s). El Nodo sigue operando sin abortar.",
             esp_err_to_name(err));
    return err;
#else
    ESP_LOGW(TAG,
             "CONFIG_PM_ENABLE no está activo. Se conserva funcionamiento; no hay DFS.");
    return ESP_OK;
#endif
}

void power_light_sleep_ms(uint32_t sleep_ms)
{
    if (sleep_ms == 0) {
        return;
    }

    /* Fuente externa oficial: ESP-IDF permite despertar light sleep con timer.
     * Se usa solo si alguien llama explícitamente esta función durante pruebas.
     */
    esp_err_t err = esp_sleep_enable_timer_wakeup((uint64_t)sleep_ms * 1000ULL);
    if (err == ESP_OK) {
        err = esp_light_sleep_start();
    }

    if (err != ESP_OK) {
        ESP_LOGW(TAG,
                 "light sleep manual no disponible (%s); se usa vTaskDelay como respaldo",
                 esp_err_to_name(err));
        vTaskDelay(pdMS_TO_TICKS(sleep_ms));
    }
}
