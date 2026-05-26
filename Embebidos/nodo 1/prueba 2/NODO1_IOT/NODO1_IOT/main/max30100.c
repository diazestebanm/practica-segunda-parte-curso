/**
 * @file max30100.c
 * @brief Driver documentado del MAX30100 para frecuencia cardiaca y SpO2.
 *
 * @details
 * Configura el sensor en modo SpO2 continuo, recolecta muestras por FIFO, estima BPM con picos en la señal IR y estima SpO2 mediante razón AC/DC.
 *
 * Criterio de documentación aplicado:
 * - Se comentan decisiones de diseño, pines, buses, estructuras y flujo.
 * - Se evita modificar la lógica funcional ya probada.
 * - Los comentarios están escritos para sustentar el proyecto ante el profesor.
 *
 * El algoritmo es práctico para el prototipo académico; no debe presentarse como dispositivo médico certificado.
 */

/**
 * max30100.c
 * Driver MAX30100 para Nodo1.
 *
 * Perfil balanceado de potencia:
 *  - El sensor se despierta únicamente durante la ventana de adquisición.
 *  - Al finalizar la ventana se envía shutdown por software mediante MODE_CONFIG.
 *  - Se usa modo SpO2 a 50 Hz, pulso de 800 us y corriente LED moderada.
 *  - Se limpia el FIFO al inicio de cada ventana para procesar muestras frescas.
 *
 * Esta política coincide con el ciclo general de 10 s: medir, mostrar, transmitir
 * y volver a reposo sin mantener activo el subsistema óptico todo el tiempo.
 */
#include "max30100.h"

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_err.h"

#include "driver/i2c.h"
#include "driver/gpio.h"

static const char *TAG = "MAX30100";

#define MAX_I2C_PORT        I2C_NUM_1
#define MAX_I2C_SDA_PIN     17
#define MAX_I2C_SCL_PIN     18
#define MAX_I2C_FREQ_HZ     100000
#define MAX30100_INT_PIN    15
#define MAX30100_ADDR       0x57

#define REG_INT_STATUS      0x00
#define REG_INT_ENABLE      0x01
#define REG_FIFO_WR_PTR     0x02
#define REG_OVF_COUNTER     0x03
#define REG_FIFO_RD_PTR     0x04
#define REG_FIFO_DATA       0x05
#define REG_MODE_CONFIG     0x06
#define REG_SPO2_CONFIG     0x07
#define REG_LED_CONFIG      0x09
#define REG_REV_ID          0xFE
#define REG_PART_ID         0xFF

#define MODE_HR_ONLY        0x02
#define MODE_SPO2_EN        0x03
#define MODE_RESET          0x40
#define MODE_SHUTDOWN       0x80

/* 50 Hz, LED pulse width = 800 us, alta resolución desactivada.
 * Bits: SPO2_HI_RES_EN=0, SPO2_SR=000, LED_PW=10 => 0x02.
 */
#define SPO2_CFG_50HZ_800US 0x02

/* RED=17.4 mA, IR=17.4 mA típico por pulso. Si la señal sale débil: probar 0x66. */
#define LED_CFG_DEFAULT     0x55

#define SAMPLE_RATE_HZ      50
#define WINDOW_SEC          4
#define WINDOW_SAMPLES      (SAMPLE_RATE_HZ * WINDOW_SEC)
#define MIN_VALID_SAMPLES   150
#define MIN_PEAK_DIST       15

static uint16_t s_red_buf[WINDOW_SAMPLES];
static uint16_t s_ir_buf[WINDOW_SAMPLES];
static int s_buf_head = 0;
static int s_buf_count = 0;
static bool s_i2c_installed = false;

typedef struct {
    bool  finger;
    bool  bpm_valid;
    bool  spo2_valid;
    float bpm;
    float spo2;
    float dc_red;
    float dc_ir;
    float ac_red_rms;
    float ac_ir_rms;
} vitals_t;

/**
 * @brief Limita un valor flotante al rango [lo, hi].
 */
static float clampf_local(float x, float lo, float hi)
{
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

/**
 * @brief Inicializa el bus I2C externo usado por el MAX30100.
 */
static esp_err_t max_i2c_init(void)
{
    if (s_i2c_installed) {
        return ESP_OK;
    }

    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = MAX_I2C_SDA_PIN,
        .scl_io_num = MAX_I2C_SCL_PIN,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = MAX_I2C_FREQ_HZ,
    };

    esp_err_t err = i2c_param_config(MAX_I2C_PORT, &conf);
    if (err != ESP_OK) return err;

    err = i2c_driver_install(MAX_I2C_PORT, I2C_MODE_MASTER, 0, 0, 0);
    if (err == ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "I2C_NUM_1 ya estaba instalado, se reutiliza");
        s_i2c_installed = true;
        return ESP_OK;
    }
    if (err != ESP_OK) return err;

    s_i2c_installed = true;
    return ESP_OK;
}

/**
 * @brief Escribe un registro interno del MAX30100.
 */
static esp_err_t max_write_reg(uint8_t reg, uint8_t value)
{
    uint8_t data[2] = {reg, value};
    return i2c_master_write_to_device(MAX_I2C_PORT, MAX30100_ADDR,
                                      data, sizeof(data), pdMS_TO_TICKS(100));
}

/**
 * @brief Lee uno o varios bytes desde un registro interno del MAX30100.
 */
static esp_err_t max_read_reg(uint8_t reg, uint8_t *data, size_t len)
{
    return i2c_master_write_read_device(MAX_I2C_PORT, MAX30100_ADDR,
                                        &reg, 1, data, len, pdMS_TO_TICKS(100));
}

/**
 * @brief Reinicia punteros FIFO para descartar muestras viejas.
 */
static esp_err_t max_clear_fifo(void)
{
    esp_err_t err = max_write_reg(REG_FIFO_WR_PTR, 0x00);
    if (err != ESP_OK) return err;
    err = max_write_reg(REG_OVF_COUNTER, 0x00);
    if (err != ESP_OK) return err;
    return max_write_reg(REG_FIFO_RD_PTR, 0x00);
}

/**
 * @brief Verifica PART_ID y REV_ID para confirmar presencia del sensor.
 */
static esp_err_t max_identify(void)
{
    uint8_t part = 0;
    uint8_t rev = 0;

    esp_err_t err = max_read_reg(REG_PART_ID, &part, 1);
    if (err != ESP_OK) return err;

    err = max_read_reg(REG_REV_ID, &rev, 1);
    if (err != ESP_OK) return err;

    if (part != 0x11) {
        ESP_LOGE(TAG, "PART_ID inesperado: 0x%02X. Esperado para MAX30100: 0x11", part);
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "MAX30100 OK: PART_ID=0x%02X REV_ID=0x%02X", part, rev);
    return ESP_OK;
}

/**
 * @brief Calcula cuántas muestras completas hay disponibles en FIFO.
 */
static esp_err_t max_get_fifo_count(uint8_t *count)
{
    uint8_t wr = 0;
    uint8_t rd = 0;

    esp_err_t err = max_read_reg(REG_FIFO_WR_PTR, &wr, 1);
    if (err != ESP_OK) return err;

    err = max_read_reg(REG_FIFO_RD_PTR, &rd, 1);
    if (err != ESP_OK) return err;

    *count = (wr - rd) & 0x0F;
    return ESP_OK;
}

/**
 * @brief Lee una muestra de FIFO: canal IR y canal RED.
 */
static esp_err_t max_read_sample(uint16_t *red, uint16_t *ir)
{
    uint8_t data[4] = {0};
    esp_err_t err = max_read_reg(REG_FIFO_DATA, data, sizeof(data));
    if (err != ESP_OK) return err;

    *ir  = ((uint16_t)data[0] << 8) | data[1];
    *red = ((uint16_t)data[2] << 8) | data[3];
    return ESP_OK;
}

/**
 * @brief Limpia buffers circulares locales antes de una nueva ventana.
 */
static void reset_window(void)
{
    memset(s_red_buf, 0, sizeof(s_red_buf));
    memset(s_ir_buf, 0, sizeof(s_ir_buf));
    s_buf_head = 0;
    s_buf_count = 0;
}

/**
 * @brief Inserta una muestra RED/IR en el buffer circular local.
 */
static void push_sample(uint16_t red, uint16_t ir)
{
    s_red_buf[s_buf_head] = red;
    s_ir_buf[s_buf_head] = ir;
    s_buf_head = (s_buf_head + 1) % WINDOW_SAMPLES;
    if (s_buf_count < WINDOW_SAMPLES) {
        s_buf_count++;
    }
}

/**
 * @brief Copia el buffer circular a arreglos lineales para análisis.
 */
static int copy_window(uint16_t *r, uint16_t *ir)
{
    int n = s_buf_count;
    int start = s_buf_head - n;
    if (start < 0) start += WINDOW_SAMPLES;

    for (int i = 0; i < n; i++) {
        int idx = (start + i) % WINDOW_SAMPLES;
        r[i] = s_red_buf[idx];
        ir[i] = s_ir_buf[idx];
    }
    return n;
}

/**
 * @brief Estima presencia de dedo, BPM y SpO2 desde la ventana capturada.
 *
 * Se usa la señal IR para detección de picos y la razón AC/DC RED/IR para
 * aproximar SpO2. Es suficiente como evidencia académica, no como equipo médico.
 */
static vitals_t analyze_samples(void)
{
    vitals_t v = {0};
    static uint16_t r[WINDOW_SAMPLES];
    static uint16_t ir[WINDOW_SAMPLES];
    static float ir_ac[WINDOW_SAMPLES];

    int n = copy_window(r, ir);
    if (n < MIN_VALID_SAMPLES) {
        return v;
    }

    double sum_r = 0.0;
    double sum_ir = 0.0;
    uint16_t min_ir = 0xFFFF;
    uint16_t max_ir = 0;

    for (int i = 0; i < n; i++) {
        sum_r += r[i];
        sum_ir += ir[i];
        if (ir[i] < min_ir) min_ir = ir[i];
        if (ir[i] > max_ir) max_ir = ir[i];
    }

    v.dc_red = (float)(sum_r / n);
    v.dc_ir  = (float)(sum_ir / n);

    /* Umbral más bajo porque ahora se usa menor ancho de pulso que antes. */
    v.finger = (v.dc_ir > 3500.0f) && ((max_ir - min_ir) > 30);

    double sq_r = 0.0;
    double sq_ir = 0.0;

    for (int i = 0; i < n; i++) {
        float rac = (float)r[i] - v.dc_red;
        float iac = (float)ir[i] - v.dc_ir;
        sq_r += rac * rac;
        sq_ir += iac * iac;

        if (i == 0 || i == n - 1) {
            ir_ac[i] = iac;
        } else {
            ir_ac[i] = (((float)ir[i - 1] + (float)ir[i] + (float)ir[i + 1]) / 3.0f) - v.dc_ir;
        }
    }

    v.ac_red_rms = sqrtf((float)(sq_r / n));
    v.ac_ir_rms  = sqrtf((float)(sq_ir / n));

    if (v.dc_red > 1.0f && v.dc_ir > 1.0f &&
        v.ac_red_rms > 1.0f && v.ac_ir_rms > 1.0f) {
        float ratio = (v.ac_red_rms / v.dc_red) / (v.ac_ir_rms / v.dc_ir);
        v.spo2 = clampf_local(110.0f - 25.0f * ratio, 0.0f, 100.0f);
        v.spo2_valid = v.finger &&
                       (v.spo2 >= 70.0f && v.spo2 <= 100.0f) &&
                       (ratio > 0.2f && ratio < 2.0f);
    }

    float thr = fmaxf(18.0f, v.ac_ir_rms * 0.45f);
    int last_peak = -1000;
    int intervals = 0;
    int interval_sum = 0;

    for (int i = 1; i < n - 1; i++) {
        bool peak = (ir_ac[i] > thr) &&
                    (ir_ac[i] > ir_ac[i - 1]) &&
                    (ir_ac[i] >= ir_ac[i + 1]);

        if (peak && (i - last_peak) >= MIN_PEAK_DIST) {
            if (last_peak >= 0) {
                interval_sum += (i - last_peak);
                intervals++;
            }
            last_peak = i;
        }
    }

    if (intervals > 0) {
        float avg = (float)interval_sum / intervals;
        v.bpm = 60.0f * SAMPLE_RATE_HZ / avg;
        v.bpm_valid = v.finger && (v.bpm >= 40.0f && v.bpm <= 200.0f);
    }

    return v;
}

/**
 * @brief Activa shutdown por software del MAX30100.
 */
esp_err_t max30100_sleep(void)
{
    return max_write_reg(REG_MODE_CONFIG, MODE_SHUTDOWN);
}

/**
 * @brief Activa modo SpO2 después de estar en shutdown o reposo.
 */
esp_err_t max30100_wake(void)
{
    return max_write_reg(REG_MODE_CONFIG, MODE_SPO2_EN);
}

/**
 * @brief Inicializa y configura el MAX30100 para lectura continua balanceada.
 */
esp_err_t max30100_init(void)
{
    ESP_LOGI(TAG, "Inicializando MAX30100 en I2C_NUM_1 SDA=%d SCL=%d",
             MAX_I2C_SDA_PIN, MAX_I2C_SCL_PIN);

    esp_err_t err = max_i2c_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo inicializar I2C externo: %s", esp_err_to_name(err));
        return err;
    }

    err = max_identify();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "MAX30100 no detectado. Revisa VCC=3V3, GND, SDA=GPIO17 y SCL=GPIO18");
        return err;
    }

    err = max_write_reg(REG_MODE_CONFIG, MODE_RESET);
    if (err != ESP_OK) return err;
    vTaskDelay(pdMS_TO_TICKS(50));

    err = max_write_reg(REG_INT_ENABLE, 0x10);
    if (err != ESP_OK) return err;

    err = max_clear_fifo();
    if (err != ESP_OK) return err;

    err = max_write_reg(REG_SPO2_CONFIG, SPO2_CFG_50HZ_800US);
    if (err != ESP_OK) return err;

    err = max_write_reg(REG_LED_CONFIG, LED_CFG_DEFAULT);
    if (err != ESP_OK) return err;

    err = max_write_reg(REG_MODE_CONFIG, MODE_SPO2_EN);
    if (err != ESP_OK) return err;

    reset_window();
    vTaskDelay(pdMS_TO_TICKS(300));

    ESP_LOGI(TAG, "MAX30100 configurado: 50 Hz, 800 us, LED=0x%02X; queda en shutdown entre ciclos",
             LED_CFG_DEFAULT);
    (void)max30100_sleep();
    return ESP_OK;
}

/**
 * @brief Captura una ventana de muestras y actualiza BPM/SpO2.
 *
 * Estrategia de potencia:
 * - Despierta el MAX30100 al inicio de la ventana.
 * - Espera estabilización corta y limpia FIFO para descartar muestras viejas.
 * - Captura la ventana óptica.
 * - Entra en shutdown por software al terminar.
 *
 * Fuente técnica: el datasheet del MAX30100 indica que el sensor puede entrar
 * en power-down por software con corriente standby despreciable, manteniendo
 * alimentación conectada. Esto ahorra energía entre ciclos de 10 s.
 */
esp_err_t max30100_read(sensor_data_t *data)
{
    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    data->spo2 = 0.0f;
    data->bpm = 0.0f;

    reset_window();

    esp_err_t err = max30100_wake();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo despertar MAX30100: %s", esp_err_to_name(err));
        return err;
    }

    /*
     * No se usa un retardo inventado como requisito médico. Se deja una espera
     * corta de ingeniería para que el oscilador/AFE vuelvan a operar y luego se
     * limpia la FIFO. La ventana de 4 s posterior aporta la estabilización real.
     */
    vTaskDelay(pdMS_TO_TICKS(300));

    err = max_clear_fifo();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo limpiar FIFO: %s", esp_err_to_name(err));
        (void)max30100_sleep();
        return err;
    }

    ESP_LOGI(TAG, "Recolectando MAX30100: %d muestras aprox. (%d s), luego shutdown",
             WINDOW_SAMPLES, WINDOW_SEC);

    TickType_t start = xTaskGetTickCount();
    TickType_t timeout_ticks = pdMS_TO_TICKS((WINDOW_SEC * 1000) + 1500);

    while (s_buf_count < WINDOW_SAMPLES &&
           (xTaskGetTickCount() - start) < timeout_ticks) {
        uint8_t fifo_count = 0;
        err = max_get_fifo_count(&fifo_count);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Error leyendo punteros FIFO: %s", esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        while (fifo_count-- > 0 && s_buf_count < WINDOW_SAMPLES) {
            uint16_t red = 0;
            uint16_t ir = 0;
            err = max_read_sample(&red, &ir);
            if (err == ESP_OK) {
                push_sample(red, ir);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(12));
    }

    if (s_buf_count < MIN_VALID_SAMPLES) {
        ESP_LOGW(TAG, "Muestras insuficientes MAX30100: %d/%d", s_buf_count, WINDOW_SAMPLES);
        (void)max30100_sleep();
        return ESP_OK;
    }

    vitals_t v = analyze_samples();

    if (!v.finger) {
        ESP_LOGI(TAG, "NO_FINGER | IR_DC=%.0f AC_IR=%.1f | dedo firme sobre el sensor", v.dc_ir, v.ac_ir_rms);
        (void)max30100_sleep();
        return ESP_OK;
    }

    if (v.bpm_valid) {
        data->bpm = v.bpm;
    }

    if (v.spo2_valid) {
        data->spo2 = v.spo2;
    }

    if (v.bpm_valid && v.spo2_valid) {
        ESP_LOGI(TAG, "BPM=%.1f | SpO2=%.1f%% | IR_DC=%.0f RED_DC=%.0f",
                 data->bpm, data->spo2, v.dc_ir, v.dc_red);
    } else if (v.bpm_valid) {
        ESP_LOGI(TAG, "BPM=%.1f | SpO2 estabilizando... | IR_DC=%.0f", data->bpm, v.dc_ir);
    } else {
        ESP_LOGI(TAG, "Dedo detectado, estabilizando medición... IR_DC=%.0f AC_IR=%.1f",
                 v.dc_ir, v.ac_ir_rms);
    }

    (void)max30100_sleep();
    return ESP_OK;
}
