#include <WiFi.h>
#include "HT_SSD1306Wire.h"

/*
  ==========================================================
  PROYECTO SISTEMAS EMBEBIDOS Y TIEMPO REAL
  NODO 3 - PRUEBA 1 OFICIAL

  Funciones probadas:
  - Inicialización de OLED integrada.
  - Activación de alimentación Vext para la OLED.
  - Conexión WiFi al punto de acceso.
  - Visualización de IP, MAC y canal WiFi.
  - Impresión de datos por monitor serial.

  Tarjeta:
  - Heltec WiFi LoRa 32

  Nota:
  - No se usa LoRa en este proyecto.
  - El Nodo 3 trabajará por WiFi hacia el servidor.
  - Más adelante recibirá datos por ESP-NOW.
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

/*
  IMPORTANTE:
  Usamos el nombre "oled" y NO "display",
  porque algunas librerías de Heltec ya declaran internamente
  un objeto llamado display.
*/
SSD1306Wire oled(
  0x3C,
  100000,
  SDA_OLED,
  SCL_OLED,
  GEOMETRY_128_64,
  RST_OLED
);

// ==========================================================
// VARIABLES GLOBALES
// ==========================================================

String ipNodo3 = "Sin IP";
String macNodo3 = "Sin MAC";
int canalWiFi = 0;
int rssiWiFi = 0;
bool wifiConectado = false;

// ==========================================================
// FUNCIÓN PARA ACTIVAR ALIMENTACIÓN DE LA OLED
// ==========================================================

void activarVext() {
  pinMode(Vext, OUTPUT);

  /*
    En la mayoría de Heltec LoRa 32, Vext se activa con LOW.
    Si en tu prueba solo funcionó con HIGH, cambia LOW por HIGH.
  */
  digitalWrite(Vext, LOW);

  delay(200);
}

// ==========================================================
// FUNCIÓN PARA MOSTRAR TEXTO EN OLED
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
// FUNCIÓN PARA CONECTAR A WIFI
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
    Serial.print(" - Estado WiFi: ");
    Serial.println(WiFi.status());

    mostrarOLED(
      "NODO 3",
      "Conectando WiFi",
      "SSID: " + String(WIFI_SSID),
      "Intento: " + String(intentos),
      "",
      ""
    );
  }

  if (WiFi.status() == WL_CONNECTED) {
    wifiConectado = true;

    ipNodo3 = WiFi.localIP().toString();
    macNodo3 = WiFi.macAddress();
    canalWiFi = WiFi.channel();
    rssiWiFi = WiFi.RSSI();

    Serial.println();
    Serial.println("====================================");
    Serial.println("WIFI CONECTADO CORRECTAMENTE");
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
      "NODO 3 - WIFI OK",
      "IP: " + ipNodo3,
      "MAC:",
      macNodo3,
      "Canal: " + String(canalWiFi),
      "RSSI: " + String(rssiWiFi) + " dBm"
    );
  } else {
    wifiConectado = false;

    Serial.println();
    Serial.println("====================================");
    Serial.println("ERROR: NO SE PUDO CONECTAR AL WIFI");
    Serial.println("====================================");

    mostrarOLED(
      "NODO 3",
      "ERROR WIFI",
      "No conectado",
      "Revisar hotspot",
      "SSID/pass",
      ""
    );
  }
}

// ==========================================================
// SETUP
// ==========================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("====================================");
  Serial.println("NODO 3 - OLED + WIFI");
  Serial.println("Proyecto Sistemas Embebidos");
  Serial.println("====================================");

  activarVext();

  oled.init();
  oled.clear();

  /*
    Si la pantalla queda al revés, deja esta línea activa.
    Si se ve normal sin ella, puedes comentarla.
  */
  oled.flipScreenVertically();

  mostrarOLED(
    "NODO 3",
    "Inicializando...",
    "OLED OK",
    "Preparando WiFi",
    "",
    ""
  );

  delay(1000);

  conectarWiFi();
}

// ==========================================================
// LOOP PRINCIPAL
// ==========================================================

void loop() {
  if (WiFi.status() == WL_CONNECTED) {
    wifiConectado = true;

    ipNodo3 = WiFi.localIP().toString();
    macNodo3 = WiFi.macAddress();
    canalWiFi = WiFi.channel();
    rssiWiFi = WiFi.RSSI();

    mostrarOLED(
      "NODO 3 - ACTIVO",
      "IP: " + ipNodo3,
      "MAC:",
      macNodo3,
      "Canal: " + String(canalWiFi),
      "RSSI: " + String(rssiWiFi) + " dBm"
    );

    Serial.println();
    Serial.println("Nodo 3 activo");
    Serial.print("IP: ");
    Serial.println(ipNodo3);
    Serial.print("MAC: ");
    Serial.println(macNodo3);
    Serial.print("Canal WiFi: ");
    Serial.println(canalWiFi);
    Serial.print("RSSI: ");
    Serial.print(rssiWiFi);
    Serial.println(" dBm");
  } else {
    wifiConectado = false;

    mostrarOLED(
      "NODO 3",
      "WiFi perdido",
      "Reconectando...",
      "",
      "",
      ""
    );

    Serial.println("WiFi perdido. Intentando reconectar...");

    conectarWiFi();
  }

  delay(3000);
}