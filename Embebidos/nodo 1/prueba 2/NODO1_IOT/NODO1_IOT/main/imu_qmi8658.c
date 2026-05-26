/**
 * @file imu_qmi8658.c
 * @brief Driver documentado para la IMU QMI8658 integrada en la ESP32-S3 Touch LCD 1.28.
 *
 * @details
 * Inicializa el bus I2C interno, configura acelerómetro/giroscopio y toma una ventana de 50 muestras para calcular únicamente los promedios de los seis ejes solicitados en el requerimiento del Nodo 1.
 *
 * Criterio de documentación aplicado:
 * - Se comentan decisiones de diseño, pines, buses, estructuras y flujo.
 * - Se evita modificar la lógica funcional ya probada.
 * - Los comentarios están escritos para sustentar el proyecto ante el profesor.
 *
 * La ventana usa 50 muestras separadas 40 ms, equivalente a una ventana aproximada de 2 segundos, igualando el criterio usado por el Nodo 2.
 */

/**
 * imu_qmi8658.c
 * Driver QMI8658 (I2C) para ESP32-S3 Touch LCD 1.28
 * Ventana de muestreo: 50 muestras, 40 ms/muestra.
 * Solo se calculan promedios de acelerómetro y giroscopio, porque esos son los
 * datos medidos que el requerimiento solicita para el Nodo 1.
 *
 * Pines I2C integrados en la placa:
 *   SDA = GPIO 6  |  SCL = GPIO 7
 * Dirección: 0x6B (SA0 pin = VCC en la placa Waveshare)
 */
#include "imu_qmi8658.h"
#include "driver/i2c.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "QMI8658";

/* ── Bus I2C ── */
#define I2C_NUM         I2C_NUM_0
#define I2C_SDA         6
#define I2C_SCL         7
#define I2C_FREQ_HZ     400000
#define QMI8658_ADDR    0x6B

/* ── Registros ── */
#define REG_WHO_AM_I    0x00   /* responde 0x05 */
#define REG_CTRL1       0x02
#define REG_CTRL2       0x03   /* Accel ODR/FS  */
#define REG_CTRL3       0x04   /* Gyro  ODR/FS  */
#define REG_CTRL7       0x08   /* Enable        */
#define REG_AX_L        0x35   /* primer byte de datos */

/* ── Sensibilidades ──
   Accel ±8 g, 16 bit  →  8/32768 g/LSB
   Gyro ±512 °/s, 16 bit → 512/32768 °/LSB
   (misma escala que MPU6050 con ±8g / ±500°/s del Nodo2)           */
#define ACCEL_SCALE     (8.0f   / 32768.0f)   /* g/LSB  */
#define GYRO_SCALE      (512.0f / 32768.0f)   /* °/LSB  */

/* ── Ventana de muestreo — igual que Nodo2 ── */
#define NUM_MUESTRAS             50
#define TIEMPO_ENTRE_MUESTRAS_MS 40

/* ── Helpers I2C ── */
/**
 * @brief Escribe un registro del QMI8658 mediante I2C.
 */
static esp_err_t qmi_write(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_master_write_to_device(I2C_NUM, QMI8658_ADDR,
                                      buf, 2, pdMS_TO_TICKS(50));
}

/**
 * @brief Lee uno o varios bytes desde un registro del QMI8658.
 */
static esp_err_t qmi_read(uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_write_read_device(I2C_NUM, QMI8658_ADDR,
                                        &reg, 1, buf, len,
                                        pdMS_TO_TICKS(50));
}

/**
 * @brief Habilita acelerómetro y giroscopio antes de muestrear.
 */
esp_err_t imu_wake(void)
{
    /* CTRL7=0x03 habilita acelerómetro + giroscopio. */
    esp_err_t ret = qmi_write(REG_CTRL7, 0x03);
    if (ret == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(25));
    }
    return ret;
}

/**
 * @brief Deshabilita acelerómetro y giroscopio al terminar la ventana.
 */
esp_err_t imu_sleep(void)
{
    /* CTRL7=0x00 deshabilita accel/gyro entre ventanas de muestreo. */
    return qmi_write(REG_CTRL7, 0x00);
}

/* ── API pública ── */
/**
 * @brief Configura el controlador I2C interno y valida WHO_AM_I de la IMU.
 */
esp_err_t imu_init(void)
{
    i2c_config_t conf = {
        .mode             = I2C_MODE_MASTER,
        .sda_io_num       = I2C_SDA,
        .scl_io_num       = I2C_SCL,
        .sda_pullup_en    = GPIO_PULLUP_ENABLE,
        .scl_pullup_en    = GPIO_PULLUP_ENABLE,
        .master.clk_speed = I2C_FREQ_HZ,
    };

    esp_err_t ret = i2c_param_config(I2C_NUM, &conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo configurar I2C QMI8658: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = i2c_driver_install(I2C_NUM, I2C_MODE_MASTER, 0, 0, 0);
    if (ret == ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "I2C_NUM_0 ya estaba instalado; se reutiliza para QMI8658");
        ret = ESP_OK;
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo instalar driver I2C QMI8658: %s", esp_err_to_name(ret));
        return ret;
    }

    /* Verificar WHO_AM_I */
    uint8_t who = 0;
    ret = qmi_read(REG_WHO_AM_I, &who, 1);
    if (ret != ESP_OK || who != 0x05) {
        ESP_LOGE(TAG, "QMI8658 no detectado (who=0x%02X, ret=%s)", who, esp_err_to_name(ret));
        return (ret != ESP_OK) ? ret : ESP_FAIL;
    }
    ESP_LOGI(TAG, "QMI8658 OK (who=0x%02X)", who);

    /* Accel ±8g, ~59 Hz */
    ret = qmi_write(REG_CTRL2, 0x13);
    if (ret != ESP_OK) return ret;

    /* Gyro ±512°/s, ~59 Hz */
    ret = qmi_write(REG_CTRL3, 0x53);
    if (ret != ESP_OK) return ret;

    /* Habilitar brevemente accel + gyro para validar configuración. */
    ret = imu_wake();
    if (ret != ESP_OK) return ret;

    vTaskDelay(pdMS_TO_TICKS(100));

    ret = imu_sleep();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "No se pudo dejar QMI8658 en reposo inicial: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "QMI8658 configurado; queda en reposo hasta la siguiente ventana");
    return ESP_OK;
}

/* Lee una sola muestra cruda. Retorna ESP_OK si exitoso. */
static esp_err_t qmi_leer_muestra(float *ax, float *ay, float *az,
                                   float *gx, float *gy, float *gz)
{
    uint8_t raw[12];
    esp_err_t ret = qmi_read(REG_AX_L, raw, 12);
    if (ret != ESP_OK) return ret;

    *ax = (int16_t)((raw[1]  << 8) | raw[0])  * ACCEL_SCALE;
    *ay = (int16_t)((raw[3]  << 8) | raw[2])  * ACCEL_SCALE;
    *az = (int16_t)((raw[5]  << 8) | raw[4])  * ACCEL_SCALE;
    *gx = (int16_t)((raw[7]  << 8) | raw[6])  * GYRO_SCALE;
    *gy = (int16_t)((raw[9]  << 8) | raw[8])  * GYRO_SCALE;
    *gz = (int16_t)((raw[11] << 8) | raw[10]) * GYRO_SCALE;
    return ESP_OK;
}

/**
 * @brief Toma 50 muestras y calcula el promedio de los seis ejes de la IMU.
 *
 * @param data Estructura donde se almacenan los datos medidos del Nodo 1.
 *
 * @details
 * Esta función fue ajustada después de revisar el requerimiento: el Nodo 1 solo
 * debe medir acelerómetro y giroscopio en todos los ejes. No se calculan
 * métricas derivadas ni clasificaciones locales adicionales, porque eso aumenta
 * tiempo de CPU y no forma parte de las variables que debe presentar/enviar este
 * nodo. Esta simplificación también ayuda a la eficiencia energética al reducir
 * operaciones de punto flotante innecesarias.
 */
esp_err_t imu_tomar_ventana(sensor_data_t *data)
{
    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    float sax = 0.0f, say = 0.0f, saz = 0.0f;
    float sgx = 0.0f, sgy = 0.0f, sgz = 0.0f;
    int validas = 0;

    esp_err_t ret_wake = imu_wake();
    if (ret_wake != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo despertar QMI8658: %s", esp_err_to_name(ret_wake));
        return ret_wake;
    }

    ESP_LOGI(TAG, "Tomando ventana %d muestras IMU...", NUM_MUESTRAS);

    for (int i = 0; i < NUM_MUESTRAS; i++) {
        float ax, ay, az, gx, gy, gz;
        if (qmi_leer_muestra(&ax, &ay, &az, &gx, &gy, &gz) == ESP_OK) {
            sax += ax;
            say += ay;
            saz += az;
            sgx += gx;
            sgy += gy;
            sgz += gz;
            validas++;
        }

        /*
         * vTaskDelay() bloquea la tarea mientras se espera la siguiente muestra.
         * Esto evita polling activo y permite que FreeRTOS/ESP-IDF aprovechen
         * tiempos muertos, coherente con el material de clase sobre tareas y
         * temporización en ESP-IDF.
         */
        vTaskDelay(pdMS_TO_TICKS(TIEMPO_ENTRE_MUESTRAS_MS));
    }

    if (validas == 0) {
        ESP_LOGE(TAG, "Ninguna muestra válida de QMI8658");
        (void)imu_sleep();
        return ESP_FAIL;
    }

    data->accel_x = sax / validas;
    data->accel_y = say / validas;
    data->accel_z = saz / validas;
    data->gyro_x  = sgx / validas;
    data->gyro_y  = sgy / validas;
    data->gyro_z  = sgz / validas;

    ESP_LOGI(TAG, "Ventana OK: Ax=%.3f Ay=%.3f Az=%.3f Gx=%.2f Gy=%.2f Gz=%.2f",
             data->accel_x, data->accel_y, data->accel_z,
             data->gyro_x,  data->gyro_y,  data->gyro_z);

    esp_err_t ret_sleep = imu_sleep();
    if (ret_sleep != ESP_OK) {
        ESP_LOGW(TAG, "No se pudo poner QMI8658 en reposo: %s", esp_err_to_name(ret_sleep));
    }
    return ESP_OK;
}
