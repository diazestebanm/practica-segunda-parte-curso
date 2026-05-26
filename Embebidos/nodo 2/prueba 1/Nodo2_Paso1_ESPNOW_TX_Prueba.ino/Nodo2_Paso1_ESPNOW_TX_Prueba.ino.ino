#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_arduino_version.h>
#include "HT_SSD1306Wire.h"

/*
  ==========================================================
  PROYECTO SISTEMAS EMBEBIDOS Y TIEMPO REAL
  NODO 2 - PRUEBA 1

  Funciones:
  - Inicializa OLED integrada.
  - Configura ESP-NOW como transmisor.
  - Envía datos simulados al Nodo 3 cada 10 segundos.
  - Muestra en OLED si el envío fue exitoso o falló.
  - Imprime el estado por monitor serial.

  Tarjeta:
  - Heltec WiFi LoRa 32

  Nota:
  - Esta prueba aún NO usa MPU6050 ni GPS.
  - Primero se valida la comunicación Nodo 2 -> Nodo 3.
  ==========================================================
*/

// ==========================================================
// DATOS DEL NODO 3
// ==========================================================

// MAC del Nodo 3: 48:CA:43:3C:55:EC
uint8_t MAC_NODO3[] = {0x48, 0xCA, 0x43, 0x3C, 0x55, 0xEC};

// Canal WiFi donde está trabajando el Nodo 3
const int CANAL_ESPNOW = 1;

// ==========================================================
// CONFIGURACIÓN OLED HELTEC
// ==========================================================

#ifndef SDA_OLED
#define SDA_OLED 17
#endif

#ifndef SCL_OLED
#define SCL_OLED 18
#endif

#ifndef RST_OLED
#define RST_OLED 21
#endif

#ifndef Vext
#define Vext 36
#endif

SSD1306Wire oled(
  0x3C,
  100000,
  SDA_OLED,
  SCL_OLED,
  GEOMETRY_128_64,
  RST_OLED
);

// ==========================================================
// ESTRUCTURA DEL PAQUETE DE PRUEBA
// Debe coincidir con la estructura que espera el Nodo 3.
// ==========================================================

typedef struct {
  uint8_t node_id;
  float valor1;
  float valor2;
  float valor3;
  char mensaje[32];
} paquete_prueba_t;

paquete_prueba_t paquete;

// ==========================================================
// VARIABLES GLOBALES
// ==========================================================

unsigned long contadorPaquetes = 0;
bool ultimoEnvioOK = false;
bool estadoEnvioActualizado = false;

// ==========================================================
// ACTIVAR ALIMENTACIÓN OLED
// ==========================================================

void activarVext() {
  pinMode(Vext, OUTPUT);

  /*
    En la mayoría de Heltec LoRa 32, Vext se activa con LOW.
    Si tu OLED funcionó con HIGH en las pruebas anteriores,
    cambia LOW por HIGH.
  */
  digitalWrite(Vext, LOW);

  delay(200);
}

// ==========================================================
// MOSTRAR TEXTO EN OLED
// ==========================================================

void mostrarOLED(String l1, String l2, String l3, String l4, String l5, String l6) {
  oled.clear();

  oled.setTextAlignment(TEXT_ALIGN_LEFT);
  oled.setFont(ArialMT_Plain_10);

  oled.drawString(0, 0,  l1);
  oled.drawString(0, 10, l2);
  oled.drawString(0, 20, l3);
  oled.drawString(0, 30, l4);
  oled.drawString(0, 40, l5);
  oled.drawString(0, 50, l6);

  oled.display();
}

// ==========================================================
// CONVERTIR MAC A TEXTO
// ==========================================================

String macToString(const uint8_t *mac_addr) {
  char macStr[18];

  snprintf(
    macStr,
    sizeof(macStr),
    "%02X:%02X:%02X:%02X:%02X:%02X",
    mac_addr[0],
    mac_addr[1],
    mac_addr[2],
    mac_addr[3],
    mac_addr[4],
    mac_addr[5]
  );

  return String(macStr);
}

// ==========================================================
// CALLBACK DE ENVÍO ESP-NOW
// Compatible con Arduino ESP32 Core 2.x y 3.x
// ==========================================================

#if ESP_ARDUINO_VERSION_MAJOR >= 3

void OnDataSent(const wifi_tx_info_t *tx_info, esp_now_send_status_t status) {
  ultimoEnvioOK = (status == ESP_NOW_SEND_SUCCESS);
  estadoEnvioActualizado = true;
}

#else

void OnDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
  ultimoEnvioOK = (status == ESP_NOW_SEND_SUCCESS);
  estadoEnvioActualizado = true;
}

#endif

// ==========================================================
// INICIAR ESP-NOW COMO TRANSMISOR
// ==========================================================

void iniciarEspNow() {
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.disconnect(true, true);
  delay(500);

  /*
    Fijamos el canal del Nodo 2 en el mismo canal del Nodo 3.
    Esto es muy importante porque el Nodo 3 está conectado al WiFi
    en canal 1 y recibirá ESP-NOW sobre ese mismo canal.
  */
  esp_wifi_set_channel(CANAL_ESPNOW, WIFI_SECOND_CHAN_NONE);

  Serial.println();
  Serial.println("====================================");
  Serial.println("NODO 2 - CONFIGURACION ESP-NOW TX");
  Serial.println("====================================");
  Serial.print("MAC local Nodo 2: ");
  Serial.println(WiFi.macAddress());
  Serial.print("MAC destino Nodo 3: ");
  Serial.println(macToString(MAC_NODO3));
  Serial.print("Canal ESP-NOW: ");
  Serial.println(CANAL_ESPNOW);
  Serial.println("====================================");

  mostrarOLED(
    "NODO 2",
    "Inicializando",
    "ESP-NOW TX",
    "Canal: " + String(CANAL_ESPNOW),
    "MAC N2:",
    WiFi.macAddress()
  );

  delay(1500);

  if (esp_now_init() != ESP_OK) {
    Serial.println("ERROR: No se pudo inicializar ESP-NOW");

    mostrarOLED(
      "NODO 2",
      "ERROR ESP-NOW",
      "No inicializa",
      "",
      "",
      ""
    );

    return;
  }

  esp_now_register_send_cb(OnDataSent);

  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, MAC_NODO3, 6);
  peerInfo.channel = CANAL_ESPNOW;
  peerInfo.encrypt = false;

  if (esp_now_add_peer(&peerInfo) != ESP_OK) {
    Serial.println("ERROR: No se pudo agregar el Nodo 3 como peer");

    mostrarOLED(
      "NODO 2",
      "ERROR PEER",
      "No agrega N3",
      "Revisar MAC",
      "",
      ""
    );

    return;
  }

  Serial.println("ESP-NOW inicializado correctamente.");
  Serial.println("Nodo 3 agregado como peer.");
  Serial.println("Listo para enviar datos cada 10 segundos.");

  mostrarOLED(
    "NODO 2",
    "ESP-NOW OK",
    "Destino Nodo 3",
    "Canal: " + String(CANAL_ESPNOW),
    "Envia cada 10s",
    ""
  );
}

// ==========================================================
// CREAR PAQUETE SIMULADO
// ==========================================================

void crearPaqueteSimulado() {
  contadorPaquetes++;

  paquete.node_id = 2;

  /*
    Datos simulados.
    Luego estos campos serán reemplazados por:
    - MPU6050: acelerómetro y giroscopio.
    - GPS: latitud, longitud, altitud y velocidad.
  */
  paquete.valor1 = 10.0 + contadorPaquetes;
  paquete.valor2 = 20.0 + contadorPaquetes;
  paquete.valor3 = 30.0 + contadorPaquetes;

  snprintf(paquete.mensaje, sizeof(paquete.mensaje), "Hola N3 #%lu", contadorPaquetes);
}

// ==========================================================
// ENVIAR PAQUETE AL NODO 3
// ==========================================================

void enviarPaquete() {
  crearPaqueteSimulado();

  Serial.println();
  Serial.println("====================================");
  Serial.println("ENVIANDO PAQUETE ESP-NOW");
  Serial.println("====================================");
  Serial.print("Destino: ");
  Serial.println(macToString(MAC_NODO3));
  Serial.print("Node ID: ");
  Serial.println(paquete.node_id);
  Serial.print("Valor 1: ");
  Serial.println(paquete.valor1);
  Serial.print("Valor 2: ");
  Serial.println(paquete.valor2);
  Serial.print("Valor 3: ");
  Serial.println(paquete.valor3);
  Serial.print("Mensaje: ");
  Serial.println(paquete.mensaje);

  estadoEnvioActualizado = false;

  esp_err_t resultado = esp_now_send(MAC_NODO3, (uint8_t *)&paquete, sizeof(paquete));

  if (resultado == ESP_OK) {
    Serial.println("Paquete enviado a la capa ESP-NOW.");
  } else {
    Serial.print("ERROR al llamar esp_now_send. Codigo: ");
    Serial.println(resultado);

    mostrarOLED(
      "NODO 2",
      "ERROR ENVIO",
      "esp_now_send",
      "Codigo: " + String(resultado),
      "",
      ""
    );
  }

  /*
    Esperamos brevemente a que el callback confirme si llegó a nivel MAC.
    No hacemos procesos largos dentro del callback; solo actualizamos banderas.
  */
  unsigned long t0 = millis();
  while (!estadoEnvioActualizado && millis() - t0 < 1000) {
    delay(10);
  }

  String estadoTexto;

  if (estadoEnvioActualizado) {
    estadoTexto = ultimoEnvioOK ? "OK" : "FALLO";
  } else {
    estadoTexto = "SIN ACK";
  }

  Serial.print("Estado final envio: ");
  Serial.println(estadoTexto);
  Serial.println("====================================");

  mostrarOLED(
    "NODO 2 TX",
    "Paquete: " + String(contadorPaquetes),
    "Estado: " + estadoTexto,
    "V1: " + String(paquete.valor1, 1),
    "V2: " + String(paquete.valor2, 1),
    "Cada 10 segundos"
  );
}

// ==========================================================
// SETUP
// ==========================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("====================================");
  Serial.println("NODO 2 - ESP-NOW TRANSMISOR PRUEBA");
  Serial.println("Proyecto Sistemas Embebidos");
  Serial.println("====================================");

  activarVext();

  oled.init();
  oled.clear();

  /*
    Si tu pantalla se ve bien sin esta línea, puedes comentarla.
  */
  oled.flipScreenVertically();

  mostrarOLED(
    "NODO 2",
    "Inicializando...",
    "OLED OK",
    "ESP-NOW TX",
    "",
    ""
  );

  delay(1000);

  iniciarEspNow();
}

// ==========================================================
// LOOP PRINCIPAL
// ==========================================================

void loop() {
  enviarPaquete();

  /*
    En esta prueba usamos espera simple de 10 segundos.
    En la versión final del Nodo 2, este tiempo se optimizará con
    estrategias de ahorro de energía porque irá con batería.
  */
  delay(10000);
}