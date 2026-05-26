# NODO1_IOT — Nodo 1 final documentado

## 1. ¿Qué es el Nodo 1?

El Nodo 1 es el módulo portátil de la práctica de **Sistemas Embebidos y Tiempo Real** basado en una **ESP32-S3 Touch LCD 1.28**. Su función es medir variables físicas y fisiológicas, mostrarlas localmente en la pantalla circular y enviarlas al Nodo 3 mediante **ESP-NOW** cada 10 segundos.

El Nodo 1 actúa como nodo de adquisición. No toma decisiones de alerta y no clasifica el movimiento. Esa separación es importante: el Nodo 1 mide y transmite; el Nodo 3 concentra la información, interpreta estados y genera alertas.

## 2. Hardware usado

| Subsistema | Hardware | Interfaz | Uso en el proyecto |
|---|---|---|---|
| Microcontrolador | ESP32-S3 Touch LCD 1.28 | ESP-IDF + FreeRTOS | Ejecución del firmware principal |
| Pantalla | LCD circular GC9A01A | SPI interno | Visualización local de datos |
| IMU integrada | QMI8658 | I2C interno `GPIO6/GPIO7` | Acelerómetro y giroscopio |
| Sensor fisiológico | MAX30100 | I2C externo `GPIO17/GPIO18` | SpO2 y BPM |
| Comunicación | ESP-NOW | WiFi STA sin conexión IP | Envío binario al Nodo 3 |

Configuración de comunicación usada por el firmware:

- MAC Nodo 3: `48:CA:43:3C:55:EC`.
- Canal ESP-NOW: `6`.
- Tamaño del paquete: `72 bytes`.
- Identificador de nodo: `node_id = 1`.

## 3. Variables medidas

El Nodo 1 mide y envía únicamente las variables exigidas para este nodo:

| Variable | Fuente | Unidad aproximada | Campo interno |
|---|---|---|---|
| Acelerómetro X | QMI8658 | g | `accel_x` |
| Acelerómetro Y | QMI8658 | g | `accel_y` |
| Acelerómetro Z | QMI8658 | g | `accel_z` |
| Giroscopio X | QMI8658 | °/s | `gyro_x` |
| Giroscopio Y | QMI8658 | °/s | `gyro_y` |
| Giroscopio Z | QMI8658 | °/s | `gyro_z` |
| Saturación de oxígeno | MAX30100 | % | `spo2` |
| Frecuencia cardiaca | MAX30100 | BPM | `bpm` |

## 4. Flujo de operación cada 10 segundos

El ciclo principal está implementado en `main/main.c`, dentro de la tarea FreeRTOS `task_nodo1`.

1. La pantalla se apaga visualmente para reducir consumo durante adquisición.
2. Se toma una ventana de muestras del QMI8658.
3. Se toma una ventana de muestras del MAX30100.
4. La pantalla se enciende y muestra datos frescos.
5. Se inicializa WiFi/ESP-NOW bajo demanda.
6. Se empaqueta la información en una estructura binaria de 72 bytes.
7. Se transmite el paquete hacia el Nodo 3.
8. Se apaga ESP-NOW/WiFi hasta el siguiente ciclo.
9. La pantalla queda visible por una ventana corta y luego se apaga.
10. La tarea se bloquea con `vTaskDelayUntil()` hasta completar el período de 10 segundos.

Esta lógica evita polling permanente y mantiene el ciclo temporal requerido sin dejar encendidos todo el tiempo la pantalla, el sensor óptico y la radio.

## 5. Arquitectura por módulos

| Archivo | Responsabilidad |
|---|---|
| `main/main.c` | Punto de entrada, inicialización general y tarea periódica de 10 s |
| `main/sensor_data.h` | Estructuras internas y paquete ESP-NOW compatible de 72 bytes |
| `main/imu_qmi8658.c/.h` | Driver del QMI8658 por I2C interno |
| `main/max30100.c/.h` | Driver del MAX30100 por I2C externo |
| `main/display_lcd.c/.h` | Driver de pantalla GC9A01A, layout circular y backlight PWM |
| `main/espnow_sender.c/.h` | Inicialización, envío y apagado de ESP-NOW |
| `main/power_manager.c/.h` | Configuración de política energética con ESP-IDF Power Management |

La separación por módulos está bien planteada para informe y sustentación: sensores, pantalla, comunicación, datos y energía no están mezclados en un único archivo.

## 6. Cómo compilar y flashear con ESP-IDF

Desde la raíz del proyecto:

```bash
idf.py fullclean
idf.py set-target esp32s3
idf.py build
idf.py flash monitor
```

Si ya se configuró previamente el target, puede usarse:

```bash
idf.py build
idf.py -p COMx flash monitor
```

En Windows se debe reemplazar `COMx` por el puerto real, por ejemplo `COM5`. En Linux suele ser algo como `/dev/ttyUSB0` o `/dev/ttyACM0`.

## 7. Cómo interpretar el monitor serial

Durante el arranque deberían aparecer mensajes de estos módulos:

- `MAIN`: inicio del firmware y creación de la tarea principal.
- `POWER`: configuración de DFS/política energética si está disponible.
- `QMI8658`: detección de la IMU mediante `WHO_AM_I`.
- `MAX30100`: detección mediante `PART_ID` y configuración óptica.
- `DISPLAY`: inicialización de la LCD GC9A01A y PWM del backlight.
- `ESPNOW`: MAC, canal y tamaño del paquete enviado.

Durante cada ciclo deberían observarse mensajes similares a:

```text
Ciclo N: adquisición con pantalla apagada
Ventana OK: Ax=... Ay=... Az=... Gx=... Gy=... Gz=...
Recolectando MAX30100: 200 muestras aprox. (4 s), luego shutdown
Enviando seq=N node_id=1 SpO2=... BPM=...
Intento ESP-NOW 1/3: OK
Radio ESP-NOW/WiFi apagada hasta el próximo ciclo
Ciclo activo=... ms; esperando hasta completar 10000 ms
```

Una lectura de `SpO2=0` o `BPM=0` no necesariamente indica fallo del código. Puede indicar que el dedo no está bien ubicado, que falta estabilización óptica o que la señal no pasó los criterios de validez del algoritmo académico.

## 8. Qué NO hace el Nodo 1

Este punto es clave para no defender algo incorrecto en la sustentación:

- No calcula `MOV ALTO/BAJO`.
- No clasifica caídas ni estados de actividad.
- No decide alertas.
- No mide batería.
- No usa divisor de voltaje.
- No reserva un pin ADC para batería.
- No agrega botones.
- No cambia el formato binario compatible con Nodo 3.

## 9. Generación de documentación Doxygen

El proyecto incluye un `Doxyfile` básico. Para generar documentación HTML local, instalar Doxygen y ejecutar:

```bash
doxygen Doxyfile
```

La salida esperada queda en:

```text
docs/html/index.html
```

No se incluye la carpeta HTML generada para no inflar el ZIP final y porque puede regenerarse desde el código fuente.
