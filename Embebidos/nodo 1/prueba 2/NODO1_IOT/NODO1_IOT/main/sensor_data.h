/**
 * @file sensor_data.h
 * @brief Estructuras internas del Nodo 1 y paquete binario ESP-NOW compatible.
 *
 * REQUERIMIENTO REAL DEL NODO 1
 * -----------------------------
 * El documento de práctica pide que el Nodo 1 mida y presente:
 * - Acelerómetro QMI8658 en X, Y, Z.
 * - Giroscopio QMI8658 en X, Y, Z.
 * - Saturación de oxígeno SpO2 [%].
 * - Pulso [BPM].
 *
 * En esta versión NO se calcula ni se muestra "MOV ALTO/BAJO" en el Nodo 1.
 * Esa decisión corrige una interpretación anterior: las alertas de movimiento
 * corresponden al Nodo 3, porque él concentra los datos de los nodos y genera
 * los mensajes/LEDs de alerta.
 *
 * COMPATIBILIDAD CON NODO 3
 * -------------------------
 * El Nodo 3 ya recibe correctamente el formato del Nodo 2. Por eso el Nodo 1
 * mantiene un paquete de 72 bytes y el mismo orden base de campos. No se usa
 * __attribute__((packed)), porque el Nodo 2 tampoco lo usa y eso cambiaría los
 * offsets binarios.
 *
 * IMPORTANTE
 * ----------
 * Esta versión no incluye medición de batería ni reserva pines para ello.
 */
#pragma once

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Paquete binario enviado por ESP-NOW hacia el Nodo 3.
 *
 * @details
 * Layout compatible con el paquete base de Nodo 2:
 * - node_id y seq permiten identificar y ordenar los paquetes.
 * - acc_* y gyro_* contienen las seis variables de la IMU del Nodo 1.
 * - spo2 reutiliza el primer campo flotante derivado del paquete del Nodo 2.
 * - reservado_float conserva el espacio binario de 4 bytes para mantener
 *   compatibilidad de tamaño y offsets, pero en Nodo 1 se envía en cero.
 * - bpm reutiliza el tercer campo flotante derivado del paquete del Nodo 2.
 * - los campos GPS quedan en cero porque el Nodo 1 no tiene GPS.
 *
 * Nota para Nodo 3:
 * Cuando node_id == 1, interpretar:
 * - spo2 como saturación de oxígeno del MAX30100.
 * - bpm como pulso del MAX30100.
 * - reservado_float, movimiento_reservado y campos GPS como no aplican.
 */
typedef struct {
    uint8_t  node_id;              /**< Identificador del nodo. En Nodo 1 siempre vale 1. */
    uint32_t seq;                  /**< Secuencia incremental para diagnóstico. */

    float acc_x;                   /**< Aceleración promedio eje X [g]. */
    float acc_y;                   /**< Aceleración promedio eje Y [g]. */
    float acc_z;                   /**< Aceleración promedio eje Z [g]. */

    float gyro_x;                  /**< Velocidad angular promedio eje X [°/s]. */
    float gyro_y;                  /**< Velocidad angular promedio eje Y [°/s]. */
    float gyro_z;                  /**< Velocidad angular promedio eje Z [°/s]. */

    float spo2;                    /**< SpO2 [%], offset compatible 32. */
    float reservado_float;         /**< Reservado: siempre 0.0f para mantener compatibilidad. */
    float bpm;                     /**< Pulso [BPM], offset compatible 40. */

    uint8_t movimiento_reservado;  /**< Siempre 0 en Nodo 1; evita falsas alertas en Nodo 3. */
    uint8_t gps_fix;               /**< Nodo 1 no tiene GPS: siempre 0. */
    uint8_t gps_sats;              /**< Nodo 1 no tiene GPS: siempre 0. */

    double latitud;                /**< Nodo 1 no tiene GPS: siempre 0.0. */
    double longitud;               /**< Nodo 1 no tiene GPS: siempre 0.0. */

    float altitud_m;               /**< Nodo 1 no tiene GPS: siempre 0.0f. */
    float velocidad_kmph;          /**< Nodo 1 no tiene GPS: siempre 0.0f. */
} paquete_nodo1_t;

_Static_assert(sizeof(paquete_nodo1_t) == 72,
               "paquete_nodo1_t debe medir 72 bytes para coincidir con Nodo 2 sin packed");
_Static_assert(offsetof(paquete_nodo1_t, seq) == 4,
               "Offset inesperado: seq debe iniciar en byte 4");
_Static_assert(offsetof(paquete_nodo1_t, acc_x) == 8,
               "Offset inesperado: acc_x debe iniciar en byte 8");
_Static_assert(offsetof(paquete_nodo1_t, gyro_x) == 20,
               "Offset inesperado: gyro_x debe iniciar en byte 20");
_Static_assert(offsetof(paquete_nodo1_t, spo2) == 32,
               "Offset inesperado: spo2 debe iniciar en byte 32");
_Static_assert(offsetof(paquete_nodo1_t, reservado_float) == 36,
               "Offset inesperado: reservado_float debe iniciar en byte 36");
_Static_assert(offsetof(paquete_nodo1_t, bpm) == 40,
               "Offset inesperado: bpm debe iniciar en byte 40");
_Static_assert(offsetof(paquete_nodo1_t, movimiento_reservado) == 44,
               "Offset inesperado: movimiento_reservado debe iniciar en byte 44");
_Static_assert(offsetof(paquete_nodo1_t, gps_fix) == 45,
               "Offset inesperado: gps_fix debe iniciar en byte 45");
_Static_assert(offsetof(paquete_nodo1_t, gps_sats) == 46,
               "Offset inesperado: gps_sats debe iniciar en byte 46");
_Static_assert(offsetof(paquete_nodo1_t, latitud) == 48,
               "Offset inesperado: latitud debe iniciar en byte 48");
_Static_assert(offsetof(paquete_nodo1_t, altitud_m) == 64,
               "Offset inesperado: altitud_m debe iniciar en byte 64");

/**
 * @brief Datos reales usados internamente por el Nodo 1.
 *
 * @details
 * Contiene únicamente las variables exigidas para el Nodo 1. No incluye
 * variables de batería ni cálculo de movimiento alto/bajo porque no aparecen
 * como requisito funcional de este nodo.
 */
typedef struct {
    float accel_x;                 /**< Aceleración X promedio [g]. */
    float accel_y;                 /**< Aceleración Y promedio [g]. */
    float accel_z;                 /**< Aceleración Z promedio [g]. */

    float gyro_x;                  /**< Giroscopio X promedio [°/s]. */
    float gyro_y;                  /**< Giroscopio Y promedio [°/s]. */
    float gyro_z;                  /**< Giroscopio Z promedio [°/s]. */

    float spo2;                    /**< Saturación de oxígeno estimada [%]. */
    float bpm;                     /**< Frecuencia cardíaca estimada [BPM]. */
} sensor_data_t;

#ifdef __cplusplus
}
#endif
