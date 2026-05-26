# Evidencias requeridas para informe — Nodo 1

Estas son las evidencias mínimas que se deberían capturar para defender el proyecto con seriedad. No basta con decir que funciona: hay que mostrarlo.

## 1. Montaje físico

Tomar una foto donde se vea:

- ESP32-S3 Touch LCD 1.28.
- MAX30100 conectado externamente.
- Cables `3V3`, `GND`, `SDA GPIO17`, `SCL GPIO18`.
- Ausencia de divisor de voltaje de batería.
- Ausencia de botón externo agregado.

## 2. Monitor serial de arranque

Capturar desde `idf.py flash monitor`:

- Inicio de `MAIN`.
- Inicialización de `POWER`.
- Detección de `QMI8658`.
- Detección de `MAX30100`.
- Inicialización de `DISPLAY`.
- Inicio de `task_nodo1`.

## 3. Monitor serial de sensores

Capturar al menos dos ciclos donde aparezcan:

- `Ax`, `Ay`, `Az`.
- `Gx`, `Gy`, `Gz`.
- Mensajes del MAX30100.
- `BPM` y `SpO2`, si la señal ya es válida.

Si BPM/SpO2 aparecen en cero, capturar también el mensaje que explique si no hay dedo, señal débil o estabilización.

## 4. Pantalla mostrando datos

Tomar una foto frontal de la LCD donde se vea:

- BPM.
- SpO2.
- Acelerómetro X/Y/Z.
- Giroscopio X/Y/Z.
- Texto legible dentro del área circular.

## 5. Recepción en Nodo 3

Capturar el monitor serial del Nodo 3 mostrando:

- Recepción de paquete desde Nodo 1.
- `node_id = 1`.
- Tamaño esperado de 72 bytes, si el receptor lo imprime.
- Campos de IMU, SpO2 y BPM interpretados correctamente.

## 6. Envío cada 10 segundos

Capturar una secuencia de varios ciclos donde se vea:

- `Ciclo 1`, `Ciclo 2`, `Ciclo 3` o secuencia equivalente.
- Intervalo aproximado de 10 segundos.
- Envío ESP-NOW en cada ciclo.

## 7. Evidencia de ahorro por pantalla

Tomar foto o video corto mostrando:

- Pantalla encendida con datos frescos.
- Pantalla apagada entre ciclos.
- Encendido nuevamente en el ciclo siguiente.

## 8. Evidencia de no funcionalidad agregada indebidamente

Para evitar dudas en revisión, incluir una frase o captura de código indicando:

- No hay medición de batería.
- No hay divisor de voltaje.
- No hay clasificación `MOV ALTO/BAJO` en Nodo 1.
- El campo `movimiento_reservado` se envía en cero solo por compatibilidad binaria.

## 9. Evidencia recomendada adicional

Opcional, pero útil para una sustentación más fuerte:

- Foto de la versión de placa usada.
- Captura del comando `idf.py build` exitoso.
- Captura del tamaño de la estructura o log donde se imprima paquete de 72 bytes.
- Video corto de Nodo 1 enviando y Nodo 3 recibiendo simultáneamente.
