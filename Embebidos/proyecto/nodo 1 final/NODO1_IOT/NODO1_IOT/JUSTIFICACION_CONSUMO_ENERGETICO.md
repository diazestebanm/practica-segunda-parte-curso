# Justificación de consumo energético — Nodo 1

## 1. Idea general

El Nodo 1 está pensado como un nodo portátil. Por eso no es correcto dejar todos los subsistemas activos todo el tiempo si el requerimiento solo exige medir, mostrar y enviar datos cada 10 segundos.

La estrategia aplicada no intenta prometer una autonomía exacta, porque eso solo puede comprobarse midiendo corriente real. Lo que sí hace el firmware es reducir tiempo activo de los bloques que más consumen: pantalla, sensor óptico y radio.

## 2. Pantalla con duty-cycle visual

La pantalla LCD circular no se deja visible de forma permanente. El flujo es:

1. Apagar visualmente la pantalla durante adquisición.
2. Leer sensores.
3. Encender pantalla con datos frescos.
4. Mantenerla visible una ventana corta.
5. Volverla a apagar hasta el siguiente ciclo.

Esto tiene sentido porque el usuario no necesita ver una pantalla encendida con datos viejos durante todo el período. Lo que necesita es ver la actualización cuando hay datos nuevos.

En el código, esta política aparece principalmente en:

- `display_power_on()`.
- `display_power_off()`.
- `DISPLAY_VISIBLE_MS = 3000` en `main/main.c`.
- `CICLO_MS = 10000` en `main/main.c`.

Con esa relación, la pantalla queda visible aproximadamente 3 s de cada 10 s. De forma simple:

```text
Duty visual aproximado = 3 s / 10 s = 0.30 = 30 %
```

Eso no significa que el consumo total baje exactamente 70 %, porque el sistema completo incluye CPU, sensores, reguladores y radio. Sí significa que el backlight, que suele ser una carga importante en pantallas LCD pequeñas, no permanece activo todo el tiempo.

## 3. MAX30100 entre ciclos

El MAX30100 se usa solo durante la ventana de medición. Después, el firmware lo coloca en shutdown por software.

En el código, esta política aparece en:

- `max30100_wake()`.
- `max30100_read()`.
- `max30100_sleep()`.

La decisión es razonable porque el MAX30100 usa LED rojo e infrarrojo. Mantener esos LED activos permanentemente aumenta el consumo y no es necesario si el sistema solo envía datos cada 10 segundos.

La limitación es clara: al despertarlo se requiere una pequeña estabilización, y la calidad de BPM/SpO2 depende mucho de la posición del dedo. Por eso no se debe vender esta lectura como medición médica certificada; es una lectura académica de prototipo.

## 4. Radio ESP-NOW bajo demanda

ESP-NOW se usa solo en la ventana de transmisión. El firmware:

1. Inicializa WiFi/ESP-NOW.
2. Configura canal y peer del Nodo 3.
3. Envía el paquete.
4. Espera confirmación por callback.
5. Apaga ESP-NOW/WiFi.

Esta política aparece en:

- `espnow_init()`.
- `espnow_send_data()`.
- `espnow_deinit()`.

La ventaja es que la radio no queda encendida mientras se leen sensores o mientras la pantalla está visible. Esto reduce actividad innecesaria.

Punto crítico: el canal debe coincidir con el Nodo 3. En esta versión se usa canal `6`. Si Nodo 3 está asociado a una red WiFi en otro canal, ESP-NOW puede fallar aunque el código esté bien.

## 5. Uso de FreeRTOS y espera bloqueante

El ciclo principal usa `vTaskDelayUntil()` para completar el período de 10 segundos. Eso es mejor que usar un ciclo `while` consultando tiempo constantemente, porque la tarea queda bloqueada y el scheduler puede ejecutar otras tareas o dejar el sistema en reposo.

Esta estrategia no es tan agresiva como deep sleep, pero es más estable para un prototipo con pantalla, sensores y radio bajo demanda.

## 6. Por qué no se usa deep sleep

No se implementa deep sleep en esta versión por razones prácticas:

- Deep sleep reinicia el flujo del programa al despertar.
- Complica mantener estado de pantalla y periféricos.
- Puede aumentar el tiempo de recuperación de WiFi/ESP-NOW y sensores.
- Para la práctica, primero interesa demostrar ciclo estable de 10 s, pantalla funcional, sensores y recepción en Nodo 3.

No usar deep sleep no significa que el proyecto ignore consumo. Significa que se eligió una estrategia menos agresiva y más estable para el alcance actual.

## 7. Estimación simple, sin inventar mediciones

La estimación que sí puede defenderse sin medir corriente es de tiempo activo:

```text
Período total del ciclo: 10 s
Pantalla visible aproximada: 3 s
Pantalla apagada aproximada: 7 s
Duty visual: 30 %
```

Para MAX30100 y ESP-NOW, la idea también es reducir tiempo activo, pero no se debe convertir eso en mAh o porcentaje de batería sin medición real.

## 8. Cómo medir consumo de verdad

Para afirmar autonomía o ahorro real se debe medir con hardware externo:

- Multímetro en serie con la alimentación.
- Medidor USB de corriente.
- Fuente de laboratorio con lectura de corriente.
- Analizador de potencia para perfiles de consumo, si está disponible.

Mediciones recomendadas:

1. Corriente con pantalla encendida fija.
2. Corriente con duty-cycle de pantalla.
3. Corriente durante lectura MAX30100.
4. Corriente durante envío ESP-NOW.
5. Corriente promedio de varios ciclos de 10 s.

## 9. Conclusión defendible

La optimización energética del Nodo 1 se basa en reducir el tiempo activo de pantalla, MAX30100 y radio ESP-NOW, sin cambiar el requerimiento funcional. El proyecto no promete una autonomía específica porque no se adjuntan mediciones reales. La afirmación correcta para el informe es:

> El firmware implementa una estrategia de ahorro por duty-cycle y activación bajo demanda. El ahorro energético real debe validarse experimentalmente midiendo corriente promedio en el montaje final.
