/**
 * @file display_lcd.c
 * @brief Driver SPI robusto para la LCD circular GC9A01A de la Waveshare
 *        ESP32-S3-Touch-LCD-1.28, con orientación corregida y layout circular seguro.
 *
 * CAMBIO V2 — diagnóstico aplicado:
 * - Se deja de usar el CS automático del periférico SPI y se controla CS a mano.
 *   Esto mantiene CS bajo durante cada comando con sus parámetros y durante RAMWR.
 * - Se corrige COLMOD de 0x05 a 0x55 para RGB565 en GC9A01A.
 * - Se usa una secuencia de inicialización basada en el driver oficial esp_lcd_gc9a01
 *   de Espressif y se agregan SLPOUT, NORON, INVON y DISPON explícitos.
 * - Se baja el reloj SPI a 10 MHz para depuración estable. La placa soporta más,
 *   pero primero hay que confirmar que la pantalla muestre imagen.
 * - Se agrega prueba visual obligatoria al arranque: blanco, rojo, verde, azul y
 *   luego texto. Si esto no aparece, el problema ya no está en la función que
 *   muestra los datos sino en SPI/pines/revisión/flash.
 *
 * Pines internos confirmados para Waveshare ESP32-S3-Touch-LCD-1.28 Rev3:
 *   LCD_BL   GPIO2
 *   LCD_DC   GPIO8
 *   LCD_CS   GPIO9
 *   LCD_CLK  GPIO10
 *   LCD_MOSI GPIO11
 *   LCD_MISO GPIO12  (no se necesita para escribir)
 *   LCD_RST  GPIO14
 */

#include "display_lcd.h"

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "DISPLAY";

/* ─────────────────────────────────────────────────────────────
 * Pines internos de la LCD en la tarjeta Waveshare.
 * No son los pines del conector externo verde; son conexiones internas.
 * ───────────────────────────────────────────────────────────── */
#define PIN_LCD_BL      2
#define PIN_LCD_DC      8
#define PIN_LCD_CS      9
#define PIN_LCD_SCLK    10
#define PIN_LCD_MOSI    11
#define PIN_LCD_RST     14

#define LCD_HOST        SPI2_HOST
#define LCD_WIDTH       240
#define LCD_HEIGHT      240
#define LCD_SPI_HZ      (10 * 1000 * 1000)   /* Primero estabilidad, luego se puede subir. */
#define SPI_CHUNK_BYTES 4092                 /* Seguro para DMA/stack sin PSRAM. */

/* PWM backlight. */
#define BL_LEDC_MODE       LEDC_LOW_SPEED_MODE
#define BL_LEDC_TIMER      LEDC_TIMER_0
#define BL_LEDC_CHANNEL    LEDC_CHANNEL_0
#define BL_LEDC_FREQ_HZ    5000
#define BL_LEDC_RES        LEDC_TIMER_10_BIT
#define BL_DUTY_MAX        ((1U << 10) - 1U)

/* Comandos GC9A01A / MIPI DCS. */
#define CMD_SLPOUT     0x11
#define CMD_NORON      0x13
#define CMD_INVOFF     0x20
#define CMD_INVON      0x21
#define CMD_DISPOFF    0x28
#define CMD_DISPON     0x29
#define CMD_CASET      0x2A
#define CMD_RASET      0x2B
#define CMD_RAMWR      0x2C
#define CMD_MADCTL     0x36
#define CMD_COLMOD     0x3A

/* Bits MADCTL para GC9A01A/MIPI DCS.
 * MY/MX corrigen espejo vertical/horizontal, MV intercambia X/Y y BGR ajusta orden de color.
 * En esta placa la imagen salió en espejo con MADCTL=0x00; por eso se activa MX.
 * BGR NO se activa por defecto para no alterar colores que ya venían funcionando.
 */
#define MADCTL_MY      0x80
#define MADCTL_MX      0x40
#define MADCTL_MV      0x20
#define MADCTL_BGR     0x08
#define LCD_MADCTL_VALUE   (MADCTL_MX)

/* Área lógica segura para la pantalla redonda. Aunque la memoria del GC9A01A es
 * 240x240, las esquinas físicas no existen. Todo el tablero se dibuja dentro
 * de esta zona para que no se pierdan letras en el borde circular.
 */
#define SAFE_X_MIN     28
#define SAFE_X_MAX     212
#define SAFE_Y_MIN     18
#define SAFE_Y_MAX     226

/* Colores RGB565. */
#define RGB565(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
#define C_BLACK      RGB565(0,   0,   0)
#define C_WHITE      RGB565(255, 255, 255)
#define C_GRAY       RGB565(120, 120, 120)
#define C_DARK       RGB565(10,  14,  22)
#define C_BLUE       RGB565(20,  80,  230)
#define C_CYAN       RGB565(0,   210, 220)
#define C_GREEN      RGB565(30,  220, 80)
#define C_YELLOW     RGB565(255, 210, 40)
#define C_RED        RGB565(255, 40,  40)

static spi_device_handle_t s_spi = NULL;
static bool s_display_ready = false;
static bool s_display_visible = false;  /**< true cuando el panel está en DISPLAY ON. */
static bool s_bl_ready = false;

/* ─────────────────────────────────────────────────────────────
 * Bajo nivel SPI con CS manual.
 *
 * La primera versión usaba CS automático por transacción. En algunas LCD SPI,
 * especialmente durante RAMWR, es más robusto mantener CS bajo mientras se manda
 * el comando y sus datos. Por eso aquí spics_io_num = -1 y GPIO9 se controla
 * explícitamente.
 * ───────────────────────────────────────────────────────────── */
static inline void lcd_select(void)
{
    gpio_set_level(PIN_LCD_CS, 0);
}

static inline void lcd_deselect(void)
{
    gpio_set_level(PIN_LCD_CS, 1);
}

static esp_err_t spi_tx_raw(const void *data, size_t len)
{
    if (s_spi == NULL || data == NULL || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    const uint8_t *p = (const uint8_t *)data;
    while (len > 0) {
        size_t chunk = (len > SPI_CHUNK_BYTES) ? SPI_CHUNK_BYTES : len;
        spi_transaction_t t = {
            .length = chunk * 8,
            .tx_buffer = p,
        };
        ESP_RETURN_ON_ERROR(spi_device_polling_transmit(s_spi, &t), TAG, "Fallo SPI TX");
        p += chunk;
        len -= chunk;
    }
    return ESP_OK;
}

static esp_err_t lcd_write_cmd(uint8_t cmd)
{
    lcd_select();
    gpio_set_level(PIN_LCD_DC, 0);
    esp_err_t err = spi_tx_raw(&cmd, 1);
    lcd_deselect();
    return err;
}

static esp_err_t lcd_write_cmd_data(uint8_t cmd, const void *data, size_t len)
{
    lcd_select();

    gpio_set_level(PIN_LCD_DC, 0);
    esp_err_t err = spi_tx_raw(&cmd, 1);
    if (err == ESP_OK && data != NULL && len > 0) {
        gpio_set_level(PIN_LCD_DC, 1);
        err = spi_tx_raw(data, len);
    }

    lcd_deselect();
    return err;
}

static esp_err_t lcd_write_color_data_after_ramwr(const void *data, size_t len)
{
    if (data == NULL || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t cmd = CMD_RAMWR;
    lcd_select();

    gpio_set_level(PIN_LCD_DC, 0);
    esp_err_t err = spi_tx_raw(&cmd, 1);
    if (err == ESP_OK) {
        gpio_set_level(PIN_LCD_DC, 1);
        err = spi_tx_raw(data, len);
    }

    lcd_deselect();
    return err;
}

/* ─────────────────────────────────────────────────────────────
 * Backlight
 * ───────────────────────────────────────────────────────────── */
static esp_err_t backlight_pwm_init(void)
{
    ledc_timer_config_t timer = {
        .speed_mode       = BL_LEDC_MODE,
        .timer_num        = BL_LEDC_TIMER,
        .duty_resolution  = BL_LEDC_RES,
        .freq_hz          = BL_LEDC_FREQ_HZ,
        .clk_cfg          = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "No se pudo configurar LEDC timer");

    ledc_channel_config_t ch = {
        .gpio_num   = PIN_LCD_BL,
        .speed_mode = BL_LEDC_MODE,
        .channel    = BL_LEDC_CHANNEL,
        .intr_type  = LEDC_INTR_DISABLE,
        .timer_sel  = BL_LEDC_TIMER,
        .duty       = 0,
        .hpoint     = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&ch), TAG, "No se pudo configurar LEDC channel");

    s_bl_ready = true;
    return ESP_OK;
}

/**
 * @brief Ajusta el brillo de la pantalla mediante PWM LEDC.
 *
 * @param percent Porcentaje de brillo entre 0 y 100.
 *
 * @details
 * Qué hace: convierte un porcentaje humano a duty cycle LEDC.
 * Por qué se implementó así: el material de clase presenta PWM como técnica
 * para controlar la energía entregada a una carga; aquí la carga es el
 * backlight de la LCD.
 * Cómo contribuye a eficiencia: bajar el duty cycle reduce consumo del
 * backlight sin apagarlo completamente, evitando el parpadeo brusco.
 */
void display_set_backlight_level(uint8_t percent)
{
    if (!s_bl_ready) {
        return;
    }
    if (percent > 100) {
        percent = 100;
    }

    uint32_t duty = ((uint32_t)percent * BL_DUTY_MAX) / 100U;
    ledc_set_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL, duty);
    ledc_update_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL);
}

/**
 * @brief Cambia entre brillo activo y brillo tenue sin apagar la LCD.
 *
 * @param on true para lectura/envío; false para espera entre ciclos.
 */
void display_set_backlight(bool on)
{
    display_set_backlight_level(on ? 85 : 35);
}

/**
 * @brief Reactiva visualmente la LCD sin reinicializar el controlador.
 *
 * Qué hace: si la pantalla estaba en DISPLAY OFF, envía DISPON (0x29) al
 * GC9A01A y espera un tiempo corto para que el panel vuelva a estar visible.
 * Luego sube el backlight con PWM.
 *
 * Por qué se implementó así: para el ciclo de 10 s del Nodo 1 no conviene
 * reinicializar toda la pantalla ni usar deep sleep del panel en cada vuelta;
 * DISPLAY ON/OFF es más rápido y evita parpadeos fuertes. Esta decisión se
 * basa en el enfoque de temporización por FreeRTOS visto en clase y en los
 * comandos estándar tipo MIPI DCS usados por controladores como GC9A01A.
 *
 * Cómo contribuye a eficiencia energética: permite que la pantalla permanezca
 * apagada visualmente durante la adquisición de sensores y vuelva a encender
 * solo cuando existen datos nuevos que leer.
 */
void display_power_on(void)
{
    if (!s_display_ready) {
        return;
    }

    if (!s_display_visible) {
        (void)lcd_write_cmd(CMD_DISPON);
        vTaskDelay(pdMS_TO_TICKS(20));
        s_display_visible = true;
    }

    display_set_backlight_level(85);
}

/**
 * @brief Apaga la visualización entre ciclos de medición.
 *
 * Qué hace: coloca el backlight en 0 % y envía DISPOFF (0x28). La memoria
 * gráfica del panel no se borra y el SPI queda configurado.
 *
 * Por qué se implementó así: en esta placa la LCD tiene retroiluminación;
 * apagar solo el backlight ya reduce el consumo más visible. Enviar DISPOFF
 * agrega una capa extra de ahorro sin asumir que se puede cortar alimentación
 * física al panel.
 *
 * Cómo contribuye a eficiencia energética: evita mantener iluminada una LCD
 * mientras el usuario no tiene datos nuevos que leer; el nodo mide y transmite
 * cada 10 s, pero la pantalla solo se usa en la ventana útil de lectura.
 */
void display_power_off(void)
{
    if (!s_display_ready) {
        return;
    }

    display_set_backlight_level(0);

    if (s_display_visible) {
        (void)lcd_write_cmd(CMD_DISPOFF);
        s_display_visible = false;
    }
}

/**
 * @brief Consulta el estado visual de la LCD.
 *
 * @return true si la pantalla está visible; false si está apagada por ahorro.
 */
bool display_is_visible(void)
{
    return s_display_ready && s_display_visible;
}

/* ─────────────────────────────────────────────────────────────
 * Inicialización GC9A01A.
 *
 * Se utiliza COLMOD=0x55. Este fue un punto crítico: 0x05 es típico de otros
 * controladores, pero el driver oficial de GC9A01 para ESP-IDF usa 0x55 para
 * RGB565. Con 0x05 algunos paneles quedan sin interpretar bien los píxeles.
 * ───────────────────────────────────────────────────────────── */
typedef struct {
    uint8_t cmd;
    const uint8_t *data;
    uint8_t len;
    uint16_t delay_ms;
} lcd_init_cmd_t;

#define INIT_CMD(_cmd, ...) \
    { (_cmd), (const uint8_t[]){__VA_ARGS__}, (uint8_t)sizeof((const uint8_t[]){__VA_ARGS__}), 0 }
#define INIT_CMD_DELAY(_cmd, _delay_ms, ...) \
    { (_cmd), (const uint8_t[]){__VA_ARGS__}, (uint8_t)sizeof((const uint8_t[]){__VA_ARGS__}), (_delay_ms) }
#define INIT_CMD0(_cmd, _delay_ms) \
    { (_cmd), NULL, 0, (_delay_ms) }

static esp_err_t lcd_gc9a01a_init_sequence(void)
{
    /* Salir de sleep primero, como hace el driver esp_lcd_gc9a01 de Espressif. */
    ESP_RETURN_ON_ERROR(lcd_write_cmd(CMD_SLPOUT), TAG, "Fallo SLPOUT");
    vTaskDelay(pdMS_TO_TICKS(120));

    const uint8_t madctl = LCD_MADCTL_VALUE;
    const uint8_t colmod = 0x55;  /* RGB565 correcto para GC9A01A. */
    ESP_RETURN_ON_ERROR(lcd_write_cmd_data(CMD_MADCTL, &madctl, 1), TAG, "Fallo MADCTL inicial");
    ESP_RETURN_ON_ERROR(lcd_write_cmd_data(CMD_COLMOD, &colmod, 1), TAG, "Fallo COLMOD inicial");

    const lcd_init_cmd_t init[] = {
        INIT_CMD0(0xFE, 0),
        INIT_CMD0(0xEF, 0),
        INIT_CMD(0xEB, 0x14),
        INIT_CMD(0x84, 0x60),
        INIT_CMD(0x85, 0xFF),
        INIT_CMD(0x86, 0xFF),
        INIT_CMD(0x87, 0xFF),
        INIT_CMD(0x8E, 0xFF),
        INIT_CMD(0x8F, 0xFF),
        INIT_CMD(0x88, 0x0A),
        INIT_CMD(0x89, 0x23),
        INIT_CMD(0x8A, 0x00),
        INIT_CMD(0x8B, 0x80),
        INIT_CMD(0x8C, 0x01),
        INIT_CMD(0x8D, 0x03),
        INIT_CMD(0x90, 0x08, 0x08, 0x08, 0x08),
        INIT_CMD(0xFF, 0x60, 0x01, 0x04),
        INIT_CMD(0xC3, 0x13),
        INIT_CMD(0xC4, 0x13),
        INIT_CMD(0xC9, 0x30),
        INIT_CMD(0xBE, 0x11),
        INIT_CMD(0xE1, 0x10, 0x0E),
        INIT_CMD(0xDF, 0x21, 0x0C, 0x02),
        INIT_CMD(0xF0, 0x45, 0x09, 0x08, 0x08, 0x26, 0x2A),
        INIT_CMD(0xF1, 0x43, 0x70, 0x72, 0x36, 0x37, 0x6F),
        INIT_CMD(0xF2, 0x45, 0x09, 0x08, 0x08, 0x26, 0x2A),
        INIT_CMD(0xF3, 0x43, 0x70, 0x72, 0x36, 0x37, 0x6F),
        INIT_CMD(0xED, 0x1B, 0x0B),
        INIT_CMD(0xAE, 0x77),
        INIT_CMD(0xCD, 0x63),
        INIT_CMD(0x70, 0x07, 0x07, 0x04, 0x0E, 0x0F, 0x09, 0x07, 0x08, 0x03),
        INIT_CMD(0xE8, 0x34),
        INIT_CMD(0x60, 0x38, 0x0B, 0x6D, 0x6D, 0x39, 0xF0, 0x6D, 0x6D),
        INIT_CMD(0x61, 0x38, 0xF4, 0x6D, 0x6D, 0x38, 0xF7, 0x6D, 0x6D),
        INIT_CMD(0x62, 0x38, 0x0D, 0x71, 0xED, 0x70, 0x70, 0x38, 0x0F, 0x71, 0xEF, 0x70, 0x70),
        INIT_CMD(0x63, 0x38, 0x11, 0x71, 0xF1, 0x70, 0x70, 0x38, 0x13, 0x71, 0xF3, 0x70, 0x70),
        INIT_CMD(0x64, 0x28, 0x29, 0xF1, 0x01, 0xF1, 0x00, 0x07),
        INIT_CMD(0x66, 0x3C, 0x00, 0xCD, 0x67, 0x45, 0x45, 0x10, 0x00, 0x00, 0x00),
        INIT_CMD(0x67, 0x00, 0x3C, 0x00, 0x00, 0x00, 0x01, 0x54, 0x10, 0x32, 0x98),
        INIT_CMD(0x74, 0x10, 0x45, 0x80, 0x00, 0x00, 0x4E, 0x00),
        INIT_CMD(0x98, 0x3E, 0x07),
        INIT_CMD(0x99, 0x3E, 0x07),
    };

    for (size_t i = 0; i < sizeof(init) / sizeof(init[0]); i++) {
        ESP_RETURN_ON_ERROR(lcd_write_cmd_data(init[i].cmd, init[i].data, init[i].len),
                            TAG, "Fallo init LCD cmd=0x%02X", init[i].cmd);
        if (init[i].delay_ms > 0) {
            vTaskDelay(pdMS_TO_TICKS(init[i].delay_ms));
        }
    }

    /* Reaplicar orientación y color después de la secuencia vendor. Algunos paneles
       aceptan MADCTL antes, pero dejarlo también aquí evita que un comando interno
       de inicialización lo cambie. */
    ESP_RETURN_ON_ERROR(lcd_write_cmd_data(CMD_MADCTL, &madctl, 1), TAG, "Fallo MADCTL final");
    ESP_RETURN_ON_ERROR(lcd_write_cmd_data(CMD_COLMOD, &colmod, 1), TAG, "Fallo COLMOD final");

    /* Modo normal, inversión ON y display ON. En paneles GC9A01 redondos la inversión
       suele ser necesaria para colores correctos. Aunque los colores salgan invertidos,
       debe verse imagen; luego se puede cambiar a INVOFF si hace falta. */
    ESP_RETURN_ON_ERROR(lcd_write_cmd(CMD_NORON), TAG, "Fallo NORON");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(lcd_write_cmd(CMD_INVON), TAG, "Fallo INVON");
    ESP_RETURN_ON_ERROR(lcd_write_cmd(CMD_DISPON), TAG, "Fallo DISPON");
    vTaskDelay(pdMS_TO_TICKS(120));

    return ESP_OK;
}

#undef INIT_CMD
#undef INIT_CMD_DELAY
#undef INIT_CMD0

/* ─────────────────────────────────────────────────────────────
 * Primitivas de dibujo
 * ───────────────────────────────────────────────────────────── */
static uint16_t rgb565_to_be(uint16_t color)
{
    return (uint16_t)((color << 8) | (color >> 8));
}

static esp_err_t lcd_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint8_t data[4];

    data[0] = (uint8_t)(x0 >> 8);
    data[1] = (uint8_t)(x0 & 0xFF);
    data[2] = (uint8_t)(x1 >> 8);
    data[3] = (uint8_t)(x1 & 0xFF);
    ESP_RETURN_ON_ERROR(lcd_write_cmd_data(CMD_CASET, data, sizeof(data)), TAG, "Fallo CASET");

    data[0] = (uint8_t)(y0 >> 8);
    data[1] = (uint8_t)(y0 & 0xFF);
    data[2] = (uint8_t)(y1 >> 8);
    data[3] = (uint8_t)(y1 & 0xFF);
    ESP_RETURN_ON_ERROR(lcd_write_cmd_data(CMD_RASET, data, sizeof(data)), TAG, "Fallo RASET");

    return ESP_OK;
}

static esp_err_t lcd_write_color_repeat(uint16_t color, size_t pixels)
{
    uint16_t line[LCD_WIDTH];
    uint16_t px = rgb565_to_be(color);

    size_t n = (pixels > LCD_WIDTH) ? LCD_WIDTH : pixels;
    for (size_t i = 0; i < n; i++) {
        line[i] = px;
    }

    uint8_t cmd = CMD_RAMWR;
    lcd_select();

    gpio_set_level(PIN_LCD_DC, 0);
    esp_err_t err = spi_tx_raw(&cmd, 1);

    gpio_set_level(PIN_LCD_DC, 1);
    while (err == ESP_OK && pixels > 0) {
        size_t chunk_pixels = (pixels > LCD_WIDTH) ? LCD_WIDTH : pixels;
        err = spi_tx_raw(line, chunk_pixels * sizeof(uint16_t));
        pixels -= chunk_pixels;
    }

    lcd_deselect();
    return err;
}

static esp_err_t lcd_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    if (!s_display_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    if (w <= 0 || h <= 0) {
        return ESP_OK;
    }

    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x >= LCD_WIDTH || y >= LCD_HEIGHT) {
        return ESP_OK;
    }
    if (x + w > LCD_WIDTH) {
        w = LCD_WIDTH - x;
    }
    if (y + h > LCD_HEIGHT) {
        h = LCD_HEIGHT - y;
    }
    if (w <= 0 || h <= 0) {
        return ESP_OK;
    }

    ESP_RETURN_ON_ERROR(lcd_set_window((uint16_t)x, (uint16_t)y,
                                       (uint16_t)(x + w - 1),
                                       (uint16_t)(y + h - 1)), TAG, "Fallo ventana");

    return lcd_write_color_repeat(color, (size_t)w * (size_t)h);
}

static esp_err_t lcd_fill_screen(uint16_t color)
{
    return lcd_fill_rect(0, 0, LCD_WIDTH, LCD_HEIGHT, color);
}

/* Fuente 5x7 mínima. Mantenerla dentro del driver evita depender de LVGL/TFT_eSPI. */
static void glyph5x7(char c, uint8_t out[5])
{
    memset(out, 0, 5);
    switch (c) {
    case '0': { uint8_t g[5] = {0x3E,0x51,0x49,0x45,0x3E}; memcpy(out,g,5); } break;
    case '1': { uint8_t g[5] = {0x00,0x42,0x7F,0x40,0x00}; memcpy(out,g,5); } break;
    case '2': { uint8_t g[5] = {0x42,0x61,0x51,0x49,0x46}; memcpy(out,g,5); } break;
    case '3': { uint8_t g[5] = {0x21,0x41,0x45,0x4B,0x31}; memcpy(out,g,5); } break;
    case '4': { uint8_t g[5] = {0x18,0x14,0x12,0x7F,0x10}; memcpy(out,g,5); } break;
    case '5': { uint8_t g[5] = {0x27,0x45,0x45,0x45,0x39}; memcpy(out,g,5); } break;
    case '6': { uint8_t g[5] = {0x3C,0x4A,0x49,0x49,0x30}; memcpy(out,g,5); } break;
    case '7': { uint8_t g[5] = {0x01,0x71,0x09,0x05,0x03}; memcpy(out,g,5); } break;
    case '8': { uint8_t g[5] = {0x36,0x49,0x49,0x49,0x36}; memcpy(out,g,5); } break;
    case '9': { uint8_t g[5] = {0x06,0x49,0x49,0x29,0x1E}; memcpy(out,g,5); } break;
    case 'A': { uint8_t g[5] = {0x7E,0x11,0x11,0x11,0x7E}; memcpy(out,g,5); } break;
    case 'B': { uint8_t g[5] = {0x7F,0x49,0x49,0x49,0x36}; memcpy(out,g,5); } break;
    case 'C': { uint8_t g[5] = {0x3E,0x41,0x41,0x41,0x22}; memcpy(out,g,5); } break;
    case 'D': { uint8_t g[5] = {0x7F,0x41,0x41,0x22,0x1C}; memcpy(out,g,5); } break;
    case 'E': { uint8_t g[5] = {0x7F,0x49,0x49,0x49,0x41}; memcpy(out,g,5); } break;
    case 'F': { uint8_t g[5] = {0x7F,0x09,0x09,0x09,0x01}; memcpy(out,g,5); } break;
    case 'G': { uint8_t g[5] = {0x3E,0x41,0x49,0x49,0x7A}; memcpy(out,g,5); } break;
    case 'H': { uint8_t g[5] = {0x7F,0x08,0x08,0x08,0x7F}; memcpy(out,g,5); } break;
    case 'I': { uint8_t g[5] = {0x00,0x41,0x7F,0x41,0x00}; memcpy(out,g,5); } break;
    case 'J': { uint8_t g[5] = {0x20,0x40,0x41,0x3F,0x01}; memcpy(out,g,5); } break;
    case 'K': { uint8_t g[5] = {0x7F,0x08,0x14,0x22,0x41}; memcpy(out,g,5); } break;
    case 'L': { uint8_t g[5] = {0x7F,0x40,0x40,0x40,0x40}; memcpy(out,g,5); } break;
    case 'M': { uint8_t g[5] = {0x7F,0x02,0x0C,0x02,0x7F}; memcpy(out,g,5); } break;
    case 'N': { uint8_t g[5] = {0x7F,0x04,0x08,0x10,0x7F}; memcpy(out,g,5); } break;
    case 'O': { uint8_t g[5] = {0x3E,0x41,0x41,0x41,0x3E}; memcpy(out,g,5); } break;
    case 'P': { uint8_t g[5] = {0x7F,0x09,0x09,0x09,0x06}; memcpy(out,g,5); } break;
    case 'Q': { uint8_t g[5] = {0x3E,0x41,0x51,0x21,0x5E}; memcpy(out,g,5); } break;
    case 'R': { uint8_t g[5] = {0x7F,0x09,0x19,0x29,0x46}; memcpy(out,g,5); } break;
    case 'S': { uint8_t g[5] = {0x46,0x49,0x49,0x49,0x31}; memcpy(out,g,5); } break;
    case 'T': { uint8_t g[5] = {0x01,0x01,0x7F,0x01,0x01}; memcpy(out,g,5); } break;
    case 'U': { uint8_t g[5] = {0x3F,0x40,0x40,0x40,0x3F}; memcpy(out,g,5); } break;
    case 'V': { uint8_t g[5] = {0x1F,0x20,0x40,0x20,0x1F}; memcpy(out,g,5); } break;
    case 'W': { uint8_t g[5] = {0x7F,0x20,0x18,0x20,0x7F}; memcpy(out,g,5); } break;
    case 'X': { uint8_t g[5] = {0x63,0x14,0x08,0x14,0x63}; memcpy(out,g,5); } break;
    case 'Y': { uint8_t g[5] = {0x07,0x08,0x70,0x08,0x07}; memcpy(out,g,5); } break;
    case 'Z': { uint8_t g[5] = {0x61,0x51,0x49,0x45,0x43}; memcpy(out,g,5); } break;
    case '-': { uint8_t g[5] = {0x08,0x08,0x08,0x08,0x08}; memcpy(out,g,5); } break;
    case '+': { uint8_t g[5] = {0x08,0x08,0x3E,0x08,0x08}; memcpy(out,g,5); } break;
    case '.': { uint8_t g[5] = {0x00,0x60,0x60,0x00,0x00}; memcpy(out,g,5); } break;
    case ':': { uint8_t g[5] = {0x00,0x36,0x36,0x00,0x00}; memcpy(out,g,5); } break;
    case '%': { uint8_t g[5] = {0x23,0x13,0x08,0x64,0x62}; memcpy(out,g,5); } break;
    case '/': { uint8_t g[5] = {0x20,0x10,0x08,0x04,0x02}; memcpy(out,g,5); } break;
    case ' ': default: break;
    }
}

static esp_err_t lcd_push_bitmap(int x, int y, int w, int h, const uint16_t *pixels_be)
{
    if (!s_display_ready || pixels_be == NULL || w <= 0 || h <= 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (x < 0 || y < 0 || (x + w) > LCD_WIDTH || (y + h) > LCD_HEIGHT) {
        return ESP_ERR_INVALID_ARG;
    }

    ESP_RETURN_ON_ERROR(lcd_set_window((uint16_t)x, (uint16_t)y,
                                       (uint16_t)(x + w - 1),
                                       (uint16_t)(y + h - 1)), TAG, "Fallo ventana bitmap");
    return lcd_write_color_data_after_ramwr(pixels_be, (size_t)w * (size_t)h * sizeof(uint16_t));
}

static void lcd_draw_char(int x, int y, char c, uint8_t scale, uint16_t fg, uint16_t bg)
{
    if (scale == 0) {
        return;
    }
    if (scale > 4) {
        scale = 4;
    }

    const int char_w = 6 * scale;
    const int char_h = 7 * scale;

    if (x < 0 || y < 0 || (x + char_w) > LCD_WIDTH || (y + char_h) > LCD_HEIGHT) {
        return;
    }

    uint8_t g[5];
    glyph5x7(c, g);

    uint16_t buf[6 * 4 * 7 * 4];
    uint16_t fg_be = rgb565_to_be(fg);
    uint16_t bg_be = rgb565_to_be(bg);

    for (int py = 0; py < char_h; py++) {
        int glyph_row = py / scale;
        for (int px = 0; px < char_w; px++) {
            int glyph_col = px / scale;
            uint8_t bits = (glyph_col < 5) ? g[glyph_col] : 0x00;
            bool on = (bits & (1U << glyph_row)) != 0;
            buf[py * char_w + px] = on ? fg_be : bg_be;
        }
    }

    (void)lcd_push_bitmap(x, y, char_w, char_h, buf);
}

static void lcd_draw_text(int x, int y, const char *text, uint8_t scale, uint16_t fg, uint16_t bg)
{
    if (text == NULL || scale == 0) {
        return;
    }

    while (*text != '\0') {
        lcd_draw_char(x, y, *text, scale, fg, bg);
        x += 6 * scale;
        text++;
    }
}

static int text_width_px(const char *text, uint8_t scale)
{
    if (text == NULL) {
        return 0;
    }
    return (int)strlen(text) * 6 * scale;
}

static void lcd_draw_text_center(int y, const char *text, uint8_t scale, uint16_t fg, uint16_t bg)
{
    int x = (LCD_WIDTH - text_width_px(text, scale)) / 2;
    lcd_draw_text(x, y, text, scale, fg, bg);
}

static void lcd_draw_text_center_safe(int y, const char *text, uint8_t scale, uint16_t fg, uint16_t bg)
{
    int w = text_width_px(text, scale);
    int x = (LCD_WIDTH - w) / 2;
    if (x < SAFE_X_MIN) {
        x = SAFE_X_MIN;
    }
    if ((x + w) > SAFE_X_MAX) {
        x = SAFE_X_MAX - w;
    }
    if (x < 0) {
        x = 0;
    }
    lcd_draw_text(x, y, text, scale, fg, bg);
}

static bool s_dashboard_drawn = false;
static uint32_t s_frame_counter = 0;

static void lcd_clear_area(int x, int y, int w, int h)
{
    (void)lcd_fill_rect(x, y, w, h, C_DARK);
}

static void lcd_draw_dashboard_frame(void)
{
    if (!s_display_ready) {
        return;
    }

    (void)lcd_fill_screen(C_DARK);

    /* Layout V4:
     * - La memoria es 240x240, pero la pantalla física es circular.
     * - Se evita dibujar texto en las esquinas y se baja la cabecera para que
     *   todo quede dentro del círculo visible.
     * - Las líneas largas se acortan para no perderse en los bordes.
     */
    lcd_draw_text_center_safe(22, "NODO 1", 3, C_CYAN, C_DARK);
    lcd_draw_text_center_safe(48, "MONITOR ADL", 1, C_WHITE, C_DARK);

    (void)lcd_fill_rect(42, 62, 156, 1, C_GRAY);
    (void)lcd_fill_rect(36, 112, 168, 1, C_GRAY);
    (void)lcd_fill_rect(42, 202, 156, 1, C_GRAY);

    lcd_draw_text(46, 72,  "BPM",  2, C_YELLOW, C_DARK);
    lcd_draw_text(46, 94,  "SPO2", 2, C_YELLOW, C_DARK);

    lcd_draw_text_center_safe(120, "IMU QMI8658", 1, C_YELLOW, C_DARK);
    lcd_draw_text_center_safe(180, "DATOS NODO1", 1, C_YELLOW, C_DARK);

    s_dashboard_drawn = true;
}

static void lcd_draw_value_text(int x, int y, int w, int h,
                                const char *text, uint8_t scale, uint16_t color)
{
    lcd_clear_area(x, y, w, h);
    lcd_draw_text(x, y, text, scale, color, C_DARK);
}

/* ─────────────────────────────────────────────────────────────
 * API pública
 * ───────────────────────────────────────────────────────────── */
esp_err_t display_init(void)
{
    ESP_LOGI(TAG, "Inicializando LCD GC9A01A V4: orientación corregida + layout circular seguro + PWM bajo consumo...");

    gpio_config_t io = {
        .pin_bit_mask = (1ULL << PIN_LCD_DC) | (1ULL << PIN_LCD_RST) | (1ULL << PIN_LCD_CS),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "No se pudieron configurar GPIO LCD");

    gpio_set_level(PIN_LCD_CS, 1);
    gpio_set_level(PIN_LCD_DC, 1);
    gpio_set_level(PIN_LCD_RST, 1);

    ESP_RETURN_ON_ERROR(backlight_pwm_init(), TAG, "No se pudo inicializar backlight PWM");
    display_set_backlight_level(85);

    spi_bus_config_t bus = {
        .mosi_io_num   = PIN_LCD_MOSI,
        .miso_io_num   = -1,
        .sclk_io_num   = PIN_LCD_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_WIDTH * LCD_HEIGHT * 2,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_HOST, &bus, SPI_DMA_CH_AUTO),
                        TAG, "No se pudo inicializar bus SPI LCD");

    spi_device_interface_config_t dev = {
        .clock_speed_hz = LCD_SPI_HZ,
        .mode           = 0,
        .spics_io_num   = -1,     /* CS manual en GPIO9. */
        .queue_size     = 1,
        .flags          = SPI_DEVICE_NO_DUMMY,
    };
    ESP_RETURN_ON_ERROR(spi_bus_add_device(LCD_HOST, &dev, &s_spi),
                        TAG, "No se pudo agregar LCD al bus SPI");

    /* Reset físico del controlador. */
    ESP_LOGI(TAG, "Reset físico LCD...");
    gpio_set_level(PIN_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(80));
    gpio_set_level(PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(180));

    ESP_RETURN_ON_ERROR(lcd_gc9a01a_init_sequence(), TAG, "Falló secuencia GC9A01A");

    s_display_ready = true;
    s_display_visible = true;
    display_set_backlight_level(85);

    /*
     * Se dibuja el tablero fijo de inmediato y desde aquí solo se actualizan
     * rectángulos de datos. Esta decisión reduce tráfico SPI respecto a borrar
     * toda la pantalla en cada ciclo y, por tanto, reduce tiempo activo de CPU/SPI.
     */
    lcd_draw_dashboard_frame();
    display_show_status("LCD OK", "ESPERANDO DATOS");

    ESP_LOGI(TAG, "LCD lista V4: GC9A01A, MADCTL=0x%02X, SPI=%d Hz, MOSI=%d CLK=%d CS=%d DC=%d RST=%d BL=%d",
             LCD_MADCTL_VALUE, LCD_SPI_HZ, PIN_LCD_MOSI, PIN_LCD_SCLK, PIN_LCD_CS, PIN_LCD_DC, PIN_LCD_RST, PIN_LCD_BL);
    return ESP_OK;
}

void display_show_status(const char *line1, const char *line2)
{
    if (!s_display_ready) {
        return;
    }

    /* Área inferior dentro del círculo. Se evita y=228 porque en un panel redondo
       la cuerda visible es muy estrecha y corta las letras. */
    lcd_clear_area(48, 208, 144, 26);
    if (line1 != NULL) {
        lcd_draw_text_center_safe(210, line1, 1, C_CYAN, C_DARK);
    }
    if (line2 != NULL) {
        lcd_draw_text_center_safe(222, line2, 1, C_WHITE, C_DARK);
    }
}

void display_show_data(const sensor_data_t *d)
{
    if (!s_display_ready || d == NULL) {
        return;
    }

    char line[40];
    s_frame_counter++;

    ESP_LOGI(TAG, "========== NODO1 DATOS ==========");
    ESP_LOGI(TAG, "SpO2 : %.1f %%    BPM : %.1f", d->spo2, d->bpm);
    ESP_LOGI(TAG, "Acc  X:%.3f  Y:%.3f  Z:%.3f g", d->accel_x, d->accel_y, d->accel_z);
    ESP_LOGI(TAG, "Gyro X:%.2f  Y:%.2f  Z:%.2f deg/s", d->gyro_x, d->gyro_y, d->gyro_z);
    ESP_LOGI(TAG, "=================================");

    if (!s_dashboard_drawn) {
        lcd_draw_dashboard_frame();
    }

    /*
     * No se borra toda la pantalla. Solo se limpian zonas pequeñas y centradas
     * dentro del círculo visible. Esto reduce bytes transmitidos por SPI y evita
     * parpadeo, manteniendo el requisito de datos visibles en línea.
     */
    if (d->bpm > 0.0f) {
        snprintf(line, sizeof(line), "%3.0f", d->bpm);
        lcd_draw_value_text(126, 72, 58, 18, line, 2, C_GREEN);
    } else {
        lcd_draw_value_text(126, 72, 58, 18, "---", 2, C_GRAY);
    }

    if (d->spo2 > 0.0f) {
        snprintf(line, sizeof(line), "%3.0f%%", d->spo2);
        lcd_draw_value_text(126, 94, 70, 18, line, 2, C_GREEN);
    } else {
        lcd_draw_value_text(126, 94, 70, 18, "---", 2, C_GRAY);
    }

    snprintf(line, sizeof(line), "AX%+.2f", d->accel_x);
    lcd_draw_value_text(44, 136, 86, 9, line, 1, C_WHITE);
    snprintf(line, sizeof(line), "AY%+.2f", d->accel_y);
    lcd_draw_value_text(44, 149, 86, 9, line, 1, C_WHITE);
    snprintf(line, sizeof(line), "AZ%+.2f", d->accel_z);
    lcd_draw_value_text(44, 162, 86, 9, line, 1, C_WHITE);

    snprintf(line, sizeof(line), "GX%+.0f", d->gyro_x);
    lcd_draw_value_text(132, 136, 68, 9, line, 1, C_WHITE);
    snprintf(line, sizeof(line), "GY%+.0f", d->gyro_y);
    lcd_draw_value_text(132, 149, 68, 9, line, 1, C_WHITE);
    snprintf(line, sizeof(line), "GZ%+.0f", d->gyro_z);
    lcd_draw_value_text(132, 162, 68, 9, line, 1, C_WHITE);

    /*
     * El requerimiento del Nodo 1 no pide clasificar actividad ni mostrar
     * datos adicionales. Esta zona recuerda las variables reales que presenta
     * el nodo: IMU + MAX30100.
     */
    lcd_draw_value_text(52, 184, 136, 18, "IMU + MAX30100", 1, C_CYAN);

    snprintf(line, sizeof(line), "UPD %lu", (unsigned long)s_frame_counter);
    display_show_status(line, "ACTIVA");
}
