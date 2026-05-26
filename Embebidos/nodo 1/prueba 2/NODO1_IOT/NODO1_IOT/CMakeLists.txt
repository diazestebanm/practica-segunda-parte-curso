cmake_minimum_required(VERSION 3.16)

# Se compila solo el componente del proyecto y sus dependencias reales.
# Motivo técnico: el Nodo 1 usa un driver propio SPI para la LCD GC9A01A,
# no usa esp_lcd. Limitar COMPONENTS evita compilar componentes no usados
# y reduce tiempo de build/riesgo de errores externos al código del proyecto.
set(COMPONENTS main)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(NODO1_IOT)
