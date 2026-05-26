# Esquemático textual — Nodo 1

Este archivo describe el montaje real de forma textual para incluirlo en informe o usarlo como guía de conexión. No reemplaza un esquemático eléctrico formal, pero deja claro cómo se conectan los bloques principales.

## 1. Vista general del sistema

```text
┌─────────────────────────────────────────────────────────────┐
│              ESP32-S3 Touch LCD 1.28 — Nodo 1              │
│                                                             │
│  ┌─────────────────────┐          ┌──────────────────────┐  │
│  │ LCD circular         │          │ IMU integrada         │  │
│  │ GC9A01A              │          │ QMI8658               │  │
│  │ SPI interno          │          │ I2C interno            │  │
│  │ BL GPIO2             │          │ SDA GPIO6 / SCL GPIO7  │  │
│  └─────────────────────┘          └──────────────────────┘  │
│                                                             │
│  ┌───────────────────────────────────────────────────────┐  │
│  │ Firmware ESP-IDF + FreeRTOS                            │  │
│  │ - Lee IMU                                               │  │
│  │ - Lee MAX30100                                          │  │
│  │ - Muestra datos en pantalla                             │  │
│  │ - Envía paquete ESP-NOW cada 10 s                       │  │
│  └───────────────────────────────────────────────────────┘  │
│                                                             │
│  Conector externo:                                          │
│      GPIO17  ───────────── SDA ┐                            │
│      GPIO18  ───────────── SCL ├── MAX30100                 │
│      3V3     ───────────── VCC │   SpO2 + BPM               │
│      GND     ───────────── GND ┘                            │
│                                                             │
└─────────────────────────────────────────────────────────────┘
                         │
                         │ ESP-NOW, canal 6
                         ▼
┌─────────────────────────────────────────────────────────────┐
│ Nodo 3 / Gateway                                             │
│ MAC: 48:CA:43:3C:55:EC                                       │
│ Recibe paquete binario de 72 bytes                           │
│ Interpreta node_id = 1 como datos del Nodo 1                 │
└─────────────────────────────────────────────────────────────┘
```

## 2. Conexión del MAX30100

```text
MAX30100             ESP32-S3 Touch LCD 1.28
────────             ───────────────────────
VCC       ─────────► 3V3
GND       ─────────► GND
SDA       ─────────► GPIO17
SCL       ─────────► GPIO18
INT       ─────────► No obligatorio / no usado por firmware
```

Recomendaciones:

- Mantener cables cortos para I2C.
- Verificar tierra común.
- Alimentar el módulo con 3.3 V.
- Si el módulo MAX30100 trae pull-ups externos, evitar duplicar demasiadas resistencias de pull-up en paralelo.

## 3. Alimentación

```text
Fuente / USB / batería regulada
        │
        ├──► ESP32-S3 Touch LCD 1.28
        │
        └──► MAX30100 desde 3V3 y GND de la placa
```

Esta versión no incluye medición de batería. Por tanto:

- No hay divisor resistivo.
- No hay pin ADC para batería.
- No se calcula porcentaje de batería.
- No se envía voltaje de batería al Nodo 3.

## 4. Relación con Nodo 3

El Nodo 1 no se conecta al Nodo 3 por cable. La comunicación se realiza por ESP-NOW:

```text
Nodo 1  ── ESP-NOW ──► Nodo 3
```

Parámetros usados:

- Canal: `6`.
- MAC destino: `48:CA:43:3C:55:EC`.
- Tamaño del paquete: `72 bytes`.
- Campo `node_id`: `1`.

El Nodo 3 debe leer los campos de IMU, SpO2 y BPM cuando `node_id == 1`. Los campos GPS y reservados se envían en cero porque no aplican al Nodo 1.
