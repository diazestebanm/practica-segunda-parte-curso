# Plan de pruebas — Nodo 1

Este plan está pensado para validar el proyecto antes de entregar informe y sustentación. Cada prueba incluye objetivo, procedimiento, resultado esperado, evidencia y criterio de aprobación.

## Prueba 1 — Arranque del sistema

| Campo | Descripción |
|---|---|
| Objetivo | Verificar que el firmware inicia sin reinicios continuos ni errores críticos. |
| Procedimiento | Compilar, flashear y abrir monitor serial con `idf.py flash monitor`. Reiniciar la placa una vez. |
| Resultado esperado | Aparecen logs de `MAIN`, `POWER`, `QMI8658`, `MAX30100`, `DISPLAY` y creación de `task_nodo1`. |
| Evidencia | Captura del monitor serial desde el arranque hasta el primer ciclo. |
| Criterio de aprobación | No hay bucle de reinicio; la tarea principal inicia y el sistema entra al ciclo de 10 s. |

## Prueba 2 — Detección QMI8658

| Campo | Descripción |
|---|---|
| Objetivo | Confirmar que la IMU integrada responde por I2C interno. |
| Procedimiento | Revisar el monitor serial durante el arranque. Buscar el log de detección `QMI8658 OK`. |
| Resultado esperado | El firmware lee correctamente `WHO_AM_I` y configura acelerómetro/giroscopio. |
| Evidencia | Captura donde se vea el mensaje de inicialización correcta de QMI8658. |
| Criterio de aprobación | No aparece error de I2C ni mensaje de sensor no detectado. |

## Prueba 3 — Lectura de acelerómetro y giroscopio

| Campo | Descripción |
|---|---|
| Objetivo | Verificar que se leen los seis ejes exigidos: Ax, Ay, Az, Gx, Gy, Gz. |
| Procedimiento | Dejar la placa quieta y luego moverla suavemente. Observar cambios en serial y pantalla. |
| Resultado esperado | Los valores de acelerómetro y giroscopio aparecen en cada ciclo. Al mover la placa cambian de forma coherente. |
| Evidencia | Captura del monitor serial y foto de pantalla mostrando Ax/Ay/Az/Gx/Gy/Gz. |
| Criterio de aprobación | Se muestran seis variables de IMU sin clasificar movimiento alto/bajo. |

## Prueba 4 — Detección MAX30100

| Campo | Descripción |
|---|---|
| Objetivo | Confirmar que el MAX30100 responde en el bus I2C externo. |
| Procedimiento | Conectar VCC a 3V3, GND, SDA a GPIO17 y SCL a GPIO18. Revisar arranque en monitor serial. |
| Resultado esperado | Aparece `MAX30100 OK` con `PART_ID` válido. |
| Evidencia | Foto del cableado y captura del log de detección. |
| Criterio de aprobación | El firmware no reporta `MAX30100 no detectado`. |

## Prueba 5 — Lectura BPM/SpO2

| Campo | Descripción |
|---|---|
| Objetivo | Verificar que el sensor óptico entrega BPM y SpO2 cuando hay señal válida. |
| Procedimiento | Colocar el dedo de forma firme sobre el MAX30100 durante varios ciclos. Evitar movimiento fuerte y luz externa directa. |
| Resultado esperado | El monitor serial muestra captura de muestras, detección de dedo y, si la señal es válida, BPM y SpO2 diferentes de cero. |
| Evidencia | Captura del serial con `BPM=...` y `SpO2=...`, más foto del dedo sobre el sensor. |
| Criterio de aprobación | El sensor detecta dedo y produce valores estables después de algunos ciclos. Valores en cero pueden ser aceptables solo si el log indica falta de dedo o estabilización. |

## Prueba 6 — Pantalla LCD

| Campo | Descripción |
|---|---|
| Objetivo | Validar que la LCD GC9A01A muestra información legible y no en espejo. |
| Procedimiento | Arrancar el Nodo 1 y observar la pantalla durante la ventana visible de cada ciclo. |
| Resultado esperado | La pantalla muestra BPM, SpO2, acelerómetro y giroscopio dentro del área circular segura. |
| Evidencia | Foto clara de la pantalla mostrando datos. |
| Criterio de aprobación | Texto legible, orientación correcta y sin elementos cortados de forma grave. |

## Prueba 7 — Duty-cycle de pantalla

| Campo | Descripción |
|---|---|
| Objetivo | Verificar que la pantalla no permanece encendida todo el tiempo. |
| Procedimiento | Observar varios ciclos completos. Cronometrar aproximadamente el tiempo visible y el tiempo apagado. |
| Resultado esperado | La pantalla se enciende con datos frescos, permanece visible cerca de 3 s y luego se apaga visualmente hasta el siguiente ciclo. |
| Evidencia | Video corto o dos fotos: pantalla encendida y pantalla apagada entre ciclos. |
| Criterio de aprobación | Existe apagado visual entre ciclos y no se pierde el ciclo de 10 s. |

## Prueba 8 — Envío ESP-NOW

| Campo | Descripción |
|---|---|
| Objetivo | Confirmar que el Nodo 1 transmite por ESP-NOW hacia el Nodo 3. |
| Procedimiento | Encender el Nodo 3 receptor en el mismo canal configurado. Luego iniciar Nodo 1 y revisar logs de ambos. |
| Resultado esperado | Nodo 1 muestra `Intento ESP-NOW ... OK` y Nodo 3 recibe paquete con `node_id = 1`. |
| Evidencia | Captura del monitor serial de Nodo 1 y Nodo 3. |
| Criterio de aprobación | El envío es confirmado y el Nodo 3 recibe paquetes periódicos. |

## Prueba 9 — Compatibilidad con Nodo 3

| Campo | Descripción |
|---|---|
| Objetivo | Verificar que el formato binario de 72 bytes no rompe el parser del Nodo 3. |
| Procedimiento | Revisar en Nodo 3 el tamaño recibido y los campos interpretados cuando `node_id == 1`. |
| Resultado esperado | Nodo 3 interpreta acelerómetro, giroscopio, SpO2 y BPM. Los campos GPS/reservados aparecen en cero o se ignoran. |
| Evidencia | Captura de Nodo 3 mostrando tamaño/campos recibidos. |
| Criterio de aprobación | No hay corrimiento de campos, datos basura por offsets ni errores por tamaño de estructura. |

## Prueba 10 — Ciclo de 10 segundos

| Campo | Descripción |
|---|---|
| Objetivo | Confirmar que la adquisición, visualización y transmisión respetan el ciclo temporal exigido. |
| Procedimiento | Observar timestamps del monitor serial o medir el intervalo entre dos mensajes `Ciclo N`. |
| Resultado esperado | El ciclo completo se mantiene alrededor de 10 s. Puede haber pequeñas variaciones por adquisición óptica o reintentos de ESP-NOW. |
| Evidencia | Captura del serial con varios ciclos consecutivos. |
| Criterio de aprobación | Los ciclos no se ejecutan de forma acelerada ni quedan bloqueados indefinidamente. |
