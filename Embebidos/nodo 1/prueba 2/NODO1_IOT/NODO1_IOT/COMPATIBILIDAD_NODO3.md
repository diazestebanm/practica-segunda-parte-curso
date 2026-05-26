# Compatibilidad con Nodo 3 — Paquete ESP-NOW

## 1. Resumen

El Nodo 1 conserva un paquete binario de **72 bytes** para mantener compatibilidad con el flujo ya usado por Nodo 2/Nodo 3. No se usa `packed`, porque el objetivo es conservar los offsets esperados por el receptor.

La estructura está definida en:

```text
main/sensor_data.h
```

El envío se arma en:

```text
main/espnow_sender.c
```

## 2. Identificación del paquete

| Campo | Valor en Nodo 1 | Interpretación |
|---|---:|---|
| `node_id` | `1` | El paquete viene del Nodo 1 |
| `seq` | Incremental | Número de secuencia para diagnóstico |
| Tamaño | `72 bytes` | Compatible con Nodo 2/Nodo 3 |

## 3. Formato del paquete

| Offset esperado | Campo | Tipo | Uso en Nodo 1 |
|---:|---|---|---|
| 0 | `node_id` | `uint8_t` | Siempre `1` |
| 4 | `seq` | `uint32_t` | Secuencia incremental |
| 8 | `acc_x` | `float` | Acelerómetro X |
| 12 | `acc_y` | `float` | Acelerómetro Y |
| 16 | `acc_z` | `float` | Acelerómetro Z |
| 20 | `gyro_x` | `float` | Giroscopio X |
| 24 | `gyro_y` | `float` | Giroscopio Y |
| 28 | `gyro_z` | `float` | Giroscopio Z |
| 32 | `spo2` | `float` | Saturación de oxígeno |
| 36 | `reservado_float` | `float` | Siempre `0.0f` |
| 40 | `bpm` | `float` | Frecuencia cardiaca |
| 44 | `movimiento_reservado` | `uint8_t` | Siempre `0` |
| 45 | `gps_fix` | `uint8_t` | Siempre `0` |
| 46 | `gps_sats` | `uint8_t` | Siempre `0` |
| 48 | `latitud` | `double` | Siempre `0.0` |
| 56 | `longitud` | `double` | Siempre `0.0` |
| 64 | `altitud_m` | `float` | Siempre `0.0f` |
| 68 | `velocidad_kmph` | `float` | Siempre `0.0f` |

El archivo `sensor_data.h` incluye `_Static_assert` para bloquear cambios accidentales de tamaño y offsets durante compilación.

## 4. Campos usados por Nodo 1

Cuando `node_id == 1`, el Nodo 3 debe interpretar como válidos:

- `acc_x`, `acc_y`, `acc_z`.
- `gyro_x`, `gyro_y`, `gyro_z`.
- `spo2`.
- `bpm`.
- `seq` para diagnóstico de pérdida o saltos de paquetes.

## 5. Campos reservados o en cero

Los siguientes campos se envían por compatibilidad binaria, pero no representan mediciones del Nodo 1:

- `reservado_float = 0.0f`.
- `movimiento_reservado = 0`.
- `gps_fix = 0`.
- `gps_sats = 0`.
- `latitud = 0.0`.
- `longitud = 0.0`.
- `altitud_m = 0.0f`.
- `velocidad_kmph = 0.0f`.

## 6. Cómo debe interpretar Nodo 3

Regla recomendada para Nodo 3:

```c
if (pkt.node_id == 1) {
    // Interpretar IMU + SpO2 + BPM
    // Ignorar GPS y campos reservados
    // No esperar clasificación de movimiento desde Nodo 1
}
```

El Nodo 3 puede calcular alertas o clasificaciones usando los datos recibidos, pero esa lógica no debe exigirse al Nodo 1.

## 7. Punto crítico de compatibilidad

El canal ESP-NOW debe coincidir. Esta versión del Nodo 1 usa:

```text
CANAL_ESPNOW = 6
MAC_NODO3 = 48:CA:43:3C:55:EC
```

Si el Nodo 3 está usando otro canal WiFi, puede no recibir paquetes aunque la estructura esté correcta.

## 8. Qué NO envía Nodo 1

El Nodo 1 no envía:

- Clasificación `MOV ALTO/BAJO`.
- Estado de caída.
- Porcentaje de batería.
- Voltaje de batería.
- Datos GPS reales.
- Estados de botones.

Esto es correcto para la versión final sin divisor de batería y sin lógica de clasificación local.
