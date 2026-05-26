# Tabla final de pines — Nodo 1

Esta tabla congela los pines usados por la versión documentada del proyecto `NODO1_IOT_SIN_DIVISOR_BATERIA`. No se agregan pines de batería, divisor de voltaje ni botones.

## 1. Pantalla LCD GC9A01A

Los pines de la pantalla son conexiones internas de la placa ESP32-S3 Touch LCD 1.28. No corresponden necesariamente a pines libres del conector externo.

| Señal LCD | GPIO ESP32-S3 | Dirección | Uso en firmware | Archivo |
|---|---:|---|---|---|
| `LCD_BL` | GPIO2 | Salida PWM | Backlight por LEDC | `main/display_lcd.c` |
| `LCD_DC` | GPIO8 | Salida | Selección comando/dato | `main/display_lcd.c` |
| `LCD_CS` | GPIO9 | Salida | Chip Select manual | `main/display_lcd.c` |
| `LCD_CLK` / `SCLK` | GPIO10 | Salida SPI | Reloj SPI | `main/display_lcd.c` |
| `LCD_MOSI` | GPIO11 | Salida SPI | Datos hacia LCD | `main/display_lcd.c` |
| `LCD_MISO` | GPIO12 | No usado por firmware | La LCD se escribe; no se lee | Comentado en `display_lcd.c` |
| `LCD_RST` | GPIO14 | Salida | Reset físico del controlador | `main/display_lcd.c` |

Notas técnicas:

- El firmware usa `SPI2_HOST`.
- `CS` se controla manualmente en `GPIO9`, no mediante CS automático del periférico SPI.
- El backlight se controla por PWM para permitir apagado visual y reducción de brillo.

## 2. IMU integrada QMI8658

| Señal QMI8658 | GPIO ESP32-S3 | Bus | Dirección I2C | Uso |
|---|---:|---|---:|---|
| SDA | GPIO6 | `I2C_NUM_0` | `0x6B` | Datos I2C internos |
| SCL | GPIO7 | `I2C_NUM_0` | `0x6B` | Reloj I2C interno |

Notas:

- Es un bus interno de la placa, usado para la IMU integrada.
- El firmware valida el sensor leyendo `WHO_AM_I`.
- La IMU se habilita durante la ventana de muestreo y se deja en reposo después.

## 3. MAX30100 externo

| Señal MAX30100 | GPIO ESP32-S3 | Bus | Dirección I2C | Uso |
|---|---:|---|---:|---|
| SDA | GPIO17 | `I2C_NUM_1` | `0x57` | Datos I2C externo |
| SCL | GPIO18 | `I2C_NUM_1` | `0x57` | Reloj I2C externo |
| INT | GPIO15 | No configurado | No aplica | Solo está definido como referencia; no se usa interrupción |
| VCC | 3V3 | Alimentación | No aplica | Alimentar el módulo a 3.3 V |
| GND | GND | Referencia | No aplica | Tierra común con la ESP32-S3 |

Notas:

- El firmware usa lectura por FIFO mediante I2C, no interrupciones.
- El pin `INT` del MAX30100 no es obligatorio en esta versión.
- No alimentar el MAX30100 con 5 V si el módulo no garantiza compatibilidad lógica con 3.3 V.

## 4. Pines no usados en esta versión

| Pin / función | Estado |
|---|---|
| Pin de medición de batería | No existe en esta versión |
| ADC para divisor de voltaje | No usado |
| Divisor resistivo de batería | No incluido |
| Botón externo | No incluido |
| GPIO16 | No usado por el firmware final |
| GPS | No usado por Nodo 1; campos GPS del paquete van en cero |

## 5. Advertencias de conexión

| Señal / pin | Advertencia |
|---|---|
| `RESET` / `EN` | No usar como señal de sensor. Reinicia o deshabilita el microcontrolador. |
| `BOOT` | No usar para periféricos del proyecto. Puede afectar el modo de arranque/flasheo. |
| `VSYS` | Entrada de alimentación de sistema; no debe confundirse con una señal digital. |
| `3V3` | Usar para alimentar sensores compatibles con 3.3 V. No exceder la corriente disponible de la placa. |
| `GND` | Debe ser común entre ESP32-S3 y MAX30100. Sin tierra común no habrá I2C confiable. |
| Pines internos LCD/IMU | No reutilizar. Ya están ocupados por pantalla e IMU integradas. |

## 6. Resumen rápido

- LCD: `GPIO2`, `GPIO8`, `GPIO9`, `GPIO10`, `GPIO11`, `GPIO14`.
- QMI8658: `GPIO6`, `GPIO7`.
- MAX30100: `GPIO17`, `GPIO18`.
- ESP-NOW: usa radio WiFi interna, no pines físicos adicionales.
- Batería/divisor/botón: no existen en esta versión.
