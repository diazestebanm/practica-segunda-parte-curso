# Verificación final técnica — Nodo 1

## 1. Alcance de la revisión

Se revisó el proyecto del Nodo 1 como firmware ESP-IDF/FreeRTOS para ESP32-S3 Touch LCD 1.28. La revisión se enfocó en cumplimiento del requerimiento, modularidad, compatibilidad con Nodo 3, documentación técnica y ausencia de funcionalidades que no corresponden a esta versión.

## 2. Cumplimiento del requerimiento

| Requisito | Estado | Evidencia en el proyecto |
|---|---|---|
| ESP32-S3 Touch LCD 1.28 | Cumple | Drivers LCD GC9A01A y QMI8658 internos |
| QMI8658 integrada | Cumple | `main/imu_qmi8658.c/.h` |
| MAX30100 externo | Cumple | `main/max30100.c/.h` |
| ESP-IDF + FreeRTOS | Cumple | `app_main`, `xTaskCreate`, `vTaskDelayUntil` |
| Envío cada 10 s | Cumple por diseño | `CICLO_MS = 10000U` |
| Pantalla cada 10 s | Cumple por diseño | `display_show_data()` dentro del ciclo principal |
| Acelerómetro X/Y/Z | Cumple | `sensor_data_t` y `imu_tomar_ventana()` |
| Giroscopio X/Y/Z | Cumple | `sensor_data_t` y `imu_tomar_ventana()` |
| SpO2 | Cumple | `max30100_read()` |
| BPM | Cumple | `max30100_read()` |
| No cálculo MOV alto/bajo | Cumple | No hay clasificación local; solo `movimiento_reservado = 0` |
| No batería/divisor | Cumple | No hay módulo ADC ni lectura de batería |
| Paquete compatible Nodo 3 | Cumple por estructura | `_Static_assert(sizeof(paquete_nodo1_t) == 72)` |

## 3. Observación corregida

Se encontró un comentario antiguo en `main/max30100.c` que decía que el sensor no se apagaba entre ciclos. Eso ya no correspondía al código actual, porque el firmware sí llama `max30100_sleep()` y usa shutdown por software. Se corrigió únicamente el comentario para que la documentación coincida con la implementación.

No se cambió la lógica funcional.

## 4. Modularidad

El proyecto está separado correctamente:

- Sensores: `imu_qmi8658` y `max30100`.
- Pantalla: `display_lcd`.
- Comunicación: `espnow_sender`.
- Datos compartidos: `sensor_data`.
- Energía: `power_manager`.
- Flujo principal: `main`.

Esta arquitectura es adecuada para informe y sustentación porque cada responsabilidad está localizada.

## 5. Limitaciones que requieren hardware real

No puede verificarse solo por inspección de archivos:

- Que la pantalla física se vea correctamente en esa unidad específica.
- Que el MAX30100 entregue BPM/SpO2 estables con el montaje real.
- Que el Nodo 3 esté realmente en canal 6.
- Que el alcance ESP-NOW sea suficiente en el laboratorio.
- Que el consumo promedio mejore en mA o mAh.

Esas partes deben respaldarse con fotos, capturas de monitor serial y medición eléctrica real si se quiere hablar de autonomía.

## 6. Veredicto técnico

El proyecto queda listo para documentación formal. Cumple el alcance del Nodo 1 siempre que el hardware real confirme detección de pantalla, IMU, MAX30100 y recepción ESP-NOW en Nodo 3.
