/**
 * @file espnow_sender.c
 * @brief Transmisor ESP-NOW del Nodo 1 hacia el Nodo 3.
 *
 * Política final aplicada:
 * - Formato binario compatible con Nodo 2/Nodo 3: 72 bytes, sin packed.
 * - MAC Nodo 3 y canal corregidos según el montaje trabajado: 48:CA:43:3C:55:EC, canal 6.
 * - Radio WiFi/ESP-NOW se enciende justo antes del envío y se apaga después.
 *
 * Por qué se implementó así:
 * - El Nodo 1 envía cada 10 s; no necesita radio encendida durante la lectura de
 *   sensores ni durante el tiempo visible de pantalla.
 * - Se eliminó toda medición externa adicional, así que el envío solo
 *   transporta las variables exigidas: IMU, SpO2 y BPM.
 *
 * Fuente técnica: ESP-NOW es un protocolo WiFi connectionless de Espressif y
 * requiere WiFi STA iniciado antes de esp_now_init().
 * https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html
 */
#include "espnow_sender.h"

#include <stdbool.h>
#include <string.h>

#include "esp_now.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "ESPNOW";

static const uint8_t MAC_NODO3[6] = {0x48, 0xCA, 0x43, 0x3C, 0x55, 0xEC};
#define CANAL_ESPNOW          6
#define SEND_RETRIES          3
#define SEND_TIMEOUT_MS       700
#define RETRY_DELAY_MS        120
#define ESPNOW_TX_POWER_QDBM  52  /**< 52 qdBm = 13 dBm. Suficiente en laboratorio, menor que potencia máxima. */

static volatile bool s_envio_ok    = false;
static volatile bool s_envio_listo = false;
static uint32_t s_seq = 0;

static bool s_base_ready   = false;
static bool s_wifi_inited  = false;
static bool s_wifi_started = false;
static bool s_now_ready    = false;

#define ESPNOW_RETURN_ON_ERROR(expr, label) do {                         \
    esp_err_t _err = (expr);                                             \
    if (_err != ESP_OK) {                                                \
        ESP_LOGE(TAG, "%s falló: %s", (label), esp_err_to_name(_err));  \
        return _err;                                                     \
    }                                                                    \
} while (0)

/**
 * @brief Callback de envío ESP-NOW.
 *
 * @details Guarda el estado a nivel MAC para que send_once() pueda reintentar
 * sin bloquear indefinidamente la tarea principal.
 */
static void on_data_sent(const wifi_tx_info_t *tx_info,
                         esp_now_send_status_t status)
{
    (void)tx_info;
    s_envio_ok    = (status == ESP_NOW_SEND_SUCCESS);
    s_envio_listo = true;
}

/**
 * @brief Inicializa recursos base de red una sola vez.
 */
static esp_err_t espnow_prepare_base_once(void)
{
    if (s_base_ready) {
        return ESP_OK;
    }

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    esp_netif_create_default_wifi_sta();
    s_base_ready = true;
    return ESP_OK;
}

esp_err_t espnow_init(void)
{
    ESPNOW_RETURN_ON_ERROR(espnow_prepare_base_once(), "espnow_prepare_base_once");

    if (!s_wifi_inited) {
        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        ESPNOW_RETURN_ON_ERROR(esp_wifi_init(&cfg), "esp_wifi_init");
        ESPNOW_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), "esp_wifi_set_storage");
        ESPNOW_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), "esp_wifi_set_mode");
        s_wifi_inited = true;
    }

    if (!s_wifi_started) {
        ESPNOW_RETURN_ON_ERROR(esp_wifi_start(), "esp_wifi_start");
        ESPNOW_RETURN_ON_ERROR(esp_wifi_set_channel(CANAL_ESPNOW, WIFI_SECOND_CHAN_NONE), "esp_wifi_set_channel");

        /*
         * Qué hace: desactiva modem-sleep durante la ventana corta de envío.
         * Por qué: como la radio solo se enciende para transmitir, el ahorro se
         * obtiene apagando WiFi al final; mantener PS_NONE evita latencias raras
         * en el callback de ESP-NOW.
         * Cómo ahorra: la radio permanece apagada el resto del ciclo.
         */
        ESPNOW_RETURN_ON_ERROR(esp_wifi_set_ps(WIFI_PS_NONE), "esp_wifi_set_ps NONE");

        esp_err_t txp = esp_wifi_set_max_tx_power(ESPNOW_TX_POWER_QDBM);
        if (txp != ESP_OK) {
            ESP_LOGW(TAG, "No se pudo limitar potencia TX: %s", esp_err_to_name(txp));
        }
        s_wifi_started = true;
    }

    if (!s_now_ready) {
        ESPNOW_RETURN_ON_ERROR(esp_now_init(), "esp_now_init");
        ESPNOW_RETURN_ON_ERROR(esp_now_register_send_cb(on_data_sent), "esp_now_register_send_cb");

        esp_now_peer_info_t peer = {0};
        memcpy(peer.peer_addr, MAC_NODO3, 6);
        peer.channel = CANAL_ESPNOW;
        peer.ifidx   = ESP_IF_WIFI_STA;
        peer.encrypt = false;

        esp_err_t err = esp_now_add_peer(&peer);
        if (err != ESP_OK && err != ESP_ERR_ESPNOW_EXIST) {
            ESP_LOGE(TAG, "esp_now_add_peer falló: %s", esp_err_to_name(err));
            return err;
        }
        s_now_ready = true;
    }

    ESP_LOGI(TAG,
             "ESP-NOW listo → Nodo3 %02X:%02X:%02X:%02X:%02X:%02X canal=%d paquete=%d bytes",
             MAC_NODO3[0], MAC_NODO3[1], MAC_NODO3[2],
             MAC_NODO3[3], MAC_NODO3[4], MAC_NODO3[5],
             CANAL_ESPNOW, (int)sizeof(paquete_nodo1_t));
    return ESP_OK;
}

esp_err_t espnow_deinit(void)
{
    esp_err_t first_err = ESP_OK;

    if (s_now_ready) {
        esp_err_t err = esp_now_deinit();
        if (err != ESP_OK && first_err == ESP_OK) first_err = err;
        s_now_ready = false;
    }

    if (s_wifi_started) {
        esp_err_t err = esp_wifi_stop();
        if (err != ESP_OK && first_err == ESP_OK) first_err = err;
        s_wifi_started = false;
    }

    ESP_LOGI(TAG, "Radio ESP-NOW/WiFi apagada hasta el próximo ciclo");
    return first_err;
}

/**
 * @brief Envía un paquete y espera callback con timeout.
 */
static esp_err_t send_once(const paquete_nodo1_t *pkt)
{
    s_envio_ok = false;
    s_envio_listo = false;

    esp_err_t ret = esp_now_send(MAC_NODO3, (const uint8_t *)pkt, sizeof(*pkt));
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_now_send error: %s", esp_err_to_name(ret));
        return ret;
    }

    TickType_t t0 = xTaskGetTickCount();
    while (!s_envio_listo &&
           (xTaskGetTickCount() - t0) < pdMS_TO_TICKS(SEND_TIMEOUT_MS)) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    if (!s_envio_listo) {
        ESP_LOGW(TAG, "Sin callback de envío");
        return ESP_ERR_TIMEOUT;
    }

    return s_envio_ok ? ESP_OK : ESP_FAIL;
}

esp_err_t espnow_send_data(const sensor_data_t *data)
{
    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_now_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    s_seq++;

    paquete_nodo1_t pkt = {
        .node_id = 1,
        .seq = s_seq,

        .acc_x = data->accel_x,
        .acc_y = data->accel_y,
        .acc_z = data->accel_z,

        .gyro_x = data->gyro_x,
        .gyro_y = data->gyro_y,
        .gyro_z = data->gyro_z,

        .spo2 = data->spo2,
        .reservado_float = 0.0f,
        .bpm = data->bpm,

        .movimiento_reservado = 0,
        .gps_fix = 0,
        .gps_sats = 0,

        .latitud = 0.0,
        .longitud = 0.0,
        .altitud_m = 0.0f,
        .velocidad_kmph = 0.0f,
    };

    ESP_LOGI(TAG, "Enviando seq=%lu node_id=1 SpO2=%.1f%% BPM=%.1f",
             (unsigned long)s_seq, pkt.spo2, pkt.bpm);

    esp_err_t last = ESP_FAIL;
    for (int intento = 1; intento <= SEND_RETRIES; intento++) {
        last = send_once(&pkt);
        ESP_LOGI(TAG, "Intento ESP-NOW %d/%d: %s",
                 intento, SEND_RETRIES, (last == ESP_OK) ? "OK" : "FALLO");
        if (last == ESP_OK) {
            return ESP_OK;
        }
        vTaskDelay(pdMS_TO_TICKS(RETRY_DELAY_MS));
    }

    return last;
}
