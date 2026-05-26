# Cambios finales funcionales

1. Se eliminó definitivamente el cálculo y visualización de MOV ALTO/BAJO en Nodo 1.
2. Se corrigió ESP-NOW a MAC Nodo3 48:CA:43:3C:55:EC y canal 6.
3. Se mantuvo paquete de 72 bytes compatible con Nodo 2/Nodo 3.
4. Se eliminó toda medición externa de batería: sin pin reservado, sin porcentaje y sin módulo dedicado.
5. La LCD GC9A01A queda apagada durante adquisición y se enciende solo con datos frescos.
6. El MAX30100 entra en shutdown entre ciclos para reducir consumo.
7. ESP-NOW/WiFi se enciende solo durante transmisión y se apaga luego del callback.
8. Se eliminó el directorio `build/` del paquete final para evitar compilar con caché vieja.

Compilar con:

```bash
idf.py fullclean
idf.py set-target esp32s3
idf.py build
idf.py flash monitor
```
