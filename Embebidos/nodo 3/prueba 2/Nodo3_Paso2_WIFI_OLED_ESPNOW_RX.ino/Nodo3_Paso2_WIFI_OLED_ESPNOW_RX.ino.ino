#include <WiFi.h>
#include <esp_now.h>
#include "HT_SSD1306Wire.h"

/*
  ==========================================================
  PROYECTO SISTEMAS EMBEBIDOS Y TIEMPO REAL
  NODO 3 - PRUEBA 2

  Funciones:
  - Inicializa OLED integrada.
  - Conecta a WiFi.
  - Obtiene IP, MAC y canal WiFi.
  - Inicializa ESP-NOW como receptor.
  - Muestra en OLED cuando recibe un paquete.
  - Imprime por Serial el contenido recibido.

  Tarjeta:
  - Heltec WiFi LoRa 32

  Nota:
  - Nodo 3 usa WiFi para servidor.
  - Nodo 3 usa ESP-NOW para recibir datos de Nodo 1 y Nodo 2.
  ==========================================================
*/

// ==========================================================
// CREDENCIALES WIFI
// ==========================================================

const char* WIFI_SSID = "Danko";
const char* WIFI_PASS = "12345678";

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
// ESTRUCTURA DE PRUEBA PARA RECIBIR DATOS
// ==========================================================

typedef struct {
  uint8_t node_id;
  float valor1;
  float valor2;
  float valor3;
  char mensaje[32];
} paquete_prueba_t;

paquete_prueba_t paqueteRecibido;

// ==========================================================
// VARIABLES GLOBALES
// ==========================================================

String ipNodo3 = "Sin IP";
String macNodo3 = "Sin MAC";
int canalWiFi = 0;
int rssiWiFi = 0;

volatile bool nuevoDato = false;

uint8_t ultimoNodeId = 0;
float ultimoValor1 = 0;
float ultimoValor2 = 0;
float ultimoValor3 = 0;
String ultimoMensaje = "Sin datos";
String ultimaMAC = "--:--:--:--:--:--";
int contadorPaquetes = 0;

// ==========================================================
// ACTIVAR ALIMENTACIÓN OLED
// ==========================================================

void activarVext() {
  pinMode(Vext, OUTPUT);

  /*
    En la mayoría de Heltec LoRa 32, Vext se activa en LOW.
    Si tu OLED solo funcionó con HIGH, cambia esta línea.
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
// CONEXIÓN WIFI
// ==========================================================

void conectarWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setSleep(false);

  WiFi.disconnect(true, true);
  delay(1000);

  Serial.println();
  Serial.println("Conectando a WiFi...");
  Serial.print("SSID: ");
  Serial.println(WIFI_SSID);

  mostrarOLED(
    "NODO 3",
    "Conectando WiFi",
    WIFI_SSID,
    "",
    "",
    ""
  );

  WiFi.begin(WIFI_SSID, WIFI_PASS);

  int intentos = 0;

  while (WiFi.status() != WL_CONNECTED && intentos < 40) {
    delay(500);
    intentos++;

    Serial.print("Intento ");
    Serial.print(intentos);
    Serial.print(" | Estado WiFi: ");
    Serial.println(WiFi.status());

    mostrarOLED(
      "NODO 3",
      "Conectando WiFi",
      "Intento: " + String(intentos),
      "",
      "",
      ""
    );
  }

  if (WiFi.status() == WL_CONNECTED) {
    ipNodo3 = WiFi.localIP().toString();
    macNodo3 = WiFi.macAddress();
    canalWiFi = WiFi.channel();
    rssiWiFi = WiFi.RSSI();

    Serial.println();
    Serial.println("====================================");
    Serial.println("WIFI CONECTADO");
    Serial.println("====================================");
    Serial.print("IP Nodo 3: ");
    Serial.println(ipNodo3);
    Serial.print("MAC Nodo 3: ");
    Serial.println(macNodo3);
    Serial.print("Canal WiFi: ");
    Serial.println(canalWiFi);
    Serial.print("RSSI: ");
    Serial.print(rssiWiFi);
    Serial.println(" dBm");
    Serial.println("====================================");

    mostrarOLED(
      "NODO 3 WIFI OK",
      "IP: " + ipNodo3,
      "MAC:",
      macNodo3,
      "Canal: " + String(canalWiFi),
      "ESP-NOW..."
    );
  } else {
    Serial.println();
    Serial.println("ERROR: NO SE PUDO CONECTAR AL WIFI");

    mostrarOLED(
      "NODO 3",
      "ERROR WIFI",
      "No conectado",
      "Revisar hotspot",
      "",
      ""
    );
  }
}

// ==========================================================
// CALLBACK DE RECEPCIÓN ESP-NOW
// Compatible con Arduino ESP32 Core 3.x
// ==========================================================

void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
  if (len == sizeof(paquete_prueba_t)) {
    memcpy(&paqueteRecibido, incomingData, sizeof(paqueteRecibido));

    ultimoNodeId = paqueteRecibido.node_id;
    ultimoValor1 = paqueteRecibido.valor1;
    ultimoValor2 = paqueteRecibido.valor2;
    ultimoValor3 = paqueteRecibido.valor3;
    ultimoMensaje = String(paqueteRecibido.mensaje);

    ultimaMAC = macToString(info->src_addr);

    contadorPaquetes++;
    nuevoDato = true;
  }
}

// ==========================================================
// INICIAR ESP-NOW
// ==========================================================

void iniciarEspNow() {
  if (esp_now_init() != ESP_OK) {
    Serial.println("ERROR: No se pudo inicializar ESP-NOW");

    mostrarOLED(
      "NODO 3",
      "ERROR ESP-NOW",
      "No inicializa",
      "",
      "",
      ""
    );

    return;
  }

  esp_now_register_recv_cb(OnDataRecv);

  Serial.println("ESP-NOW inicializado como receptor.");
  Serial.println("Esperando datos de Nodo 1 o Nodo 2...");

  mostrarOLED(
    "NODO 3",
    "WiFi + ESP-NOW OK",
    "Esperando datos",
    "Canal: " + String(canalWiFi),
    "MAC:",
    macNodo3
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
  Serial.println("NODO 3 - WIFI + OLED + ESPNOW RX");
  Serial.println("====================================");

  activarVext();

  oled.init();
  oled.clear();

  /*
    Si tu pantalla se veía bien solo comentando esta línea,
    vuelve a comentarla.
  */
  oled.flipScreenVertically();

  mostrarOLED(
    "NODO 3",
    "Inicializando...",
    "OLED OK",
    "WiFi + ESP-NOW",
    "",
    ""
  );

  delay(1000);

  conectarWiFi();

  if (WiFi.status() == WL_CONNECTED) {
    iniciarEspNow();
  }
}

// ==========================================================
// LOOP PRINCIPAL
// ==========================================================

void loop() {
  if (nuevoDato) {
    nuevoDato = false;

    Serial.println();
    Serial.println("====================================");
    Serial.println("PAQUETE ESP-NOW RECIBIDO");
    Serial.println("====================================");
    Serial.print("MAC origen: ");
    Serial.println(ultimaMAC);
    Serial.print("Node ID: ");
    Serial.println(ultimoNodeId);
    Serial.print("Valor 1: ");
    Serial.println(ultimoValor1);
    Serial.print("Valor 2: ");
    Serial.println(ultimoValor2);
    Serial.print("Valor 3: ");
    Serial.println(ultimoValor3);
    Serial.print("Mensaje: ");
    Serial.println(ultimoMensaje);
    Serial.print("Total paquetes: ");
    Serial.println(contadorPaquetes);
    Serial.println("====================================");

    mostrarOLED(
      "ESP-NOW RECIBIDO",
      "Nodo: " + String(ultimoNodeId),
      "V1: " + String(ultimoValor1, 2),
      "V2: " + String(ultimoValor2, 2),
      "V3: " + String(ultimoValor3, 2),
      "Total: " + String(contadorPaquetes)
    );
  }

  delay(100);
}