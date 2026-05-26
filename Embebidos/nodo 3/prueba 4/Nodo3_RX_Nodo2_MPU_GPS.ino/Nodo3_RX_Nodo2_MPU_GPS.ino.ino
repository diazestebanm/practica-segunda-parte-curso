#include <WiFi.h>
#include <esp_now.h>
#include <esp_arduino_version.h>
#include "HT_SSD1306Wire.h"

/*
  ==========================================================
  NODO 3 - RECEPTOR ESPNOW
  Recibe datos reales del Nodo 2:

  - MPU6050: acelerómetro y giroscopio
  - GPS: fix, latitud, longitud, altitud, velocidad, satélites

  Si el GPS no tiene fix, el Nodo 2 enviará fix_gps = 0.
  ==========================================================
*/

// ==========================================================
// WIFI DEL NODO 3
// ==========================================================

const char* WIFI_SSID = "Danko";
const char* WIFI_PASS = "12345678";

// ==========================================================
// OLED HELTEC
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
// ESTRUCTURA DEL PAQUETE DEL NODO 2
// Debe ser igual en Nodo 2 y Nodo 3.
// ==========================================================

typedef struct {
  uint8_t node_id;
  uint32_t seq;

  float acc_x;
  float acc_y;
  float acc_z;

  float gyro_x;
  float gyro_y;
  float gyro_z;

  float acc_mag_prom;
  float acc_mag_std;
  float gyro_mag_prom;

  uint8_t movimiento_alto;

  uint8_t gps_fix;
  uint8_t gps_sats;

  double latitud;
  double longitud;

  float altitud_m;
  float velocidad_kmph;
} paquete_nodo2_t;

paquete_nodo2_t ultimoPaqueteNodo2;

// ==========================================================
// VARIABLES
// ==========================================================

String ipNodo3 = "Sin IP";
String macNodo3 = "Sin MAC";
int canalWiFi = 0;
int rssiWiFi = 0;

volatile bool nuevoDatoNodo2 = false;
volatile bool paqueteInvalido = false;

int contadorPaquetesNodo2 = 0;
int longitudInvalida = 0;

uint8_t ultimaMacOrigen[6] = {0};

// ==========================================================
// OLED
// ==========================================================

void activarVext() {
  pinMode(Vext, OUTPUT);
  digitalWrite(Vext, LOW);
  delay(200);
}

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
// UTILIDADES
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
// WIFI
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
    Serial.print("Tamano paquete esperado Nodo 2: ");
    Serial.println(sizeof(paquete_nodo2_t));
    Serial.println("====================================");

    mostrarOLED(
      "NODO 3 WIFI OK",
      "IP: " + ipNodo3,
      "MAC:",
      macNodo3,
      "Canal: " + String(canalWiFi),
      "ESP-NOW RX"
    );
  } else {
    Serial.println("ERROR: No se pudo conectar al WiFi.");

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
// CALLBACK ESPNOW
// ==========================================================

#if ESP_ARDUINO_VERSION_MAJOR >= 3

void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
  if (len == sizeof(paquete_nodo2_t)) {
    memcpy(&ultimoPaqueteNodo2, incomingData, sizeof(ultimoPaqueteNodo2));
    memcpy(ultimaMacOrigen, info->src_addr, 6);

    contadorPaquetesNodo2++;
    nuevoDatoNodo2 = true;
  } else {
    longitudInvalida = len;
    paqueteInvalido = true;
  }
}

#else

void OnDataRecv(const uint8_t *mac_addr, const uint8_t *incomingData, int len) {
  if (len == sizeof(paquete_nodo2_t)) {
    memcpy(&ultimoPaqueteNodo2, incomingData, sizeof(ultimoPaqueteNodo2));
    memcpy(ultimaMacOrigen, mac_addr, 6);

    contadorPaquetesNodo2++;
    nuevoDatoNodo2 = true;
  } else {
    longitudInvalida = len;
    paqueteInvalido = true;
  }
}

#endif

// ==========================================================
// INICIAR ESPNOW
// ==========================================================

void iniciarEspNow() {
  if (esp_now_init() != ESP_OK) {
    Serial.println("ERROR: No se pudo inicializar ESP-NOW.");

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
  Serial.println("Esperando datos del Nodo 2...");

  mostrarOLED(
    "NODO 3",
    "WiFi + ESP-NOW OK",
    "Esperando Nodo 2",
    "Canal: " + String(canalWiFi),
    "MAC:",
    macNodo3
  );
}

// ==========================================================
// PROCESAR PAQUETE
// ==========================================================

void procesarPaqueteNodo2() {
  paquete_nodo2_t d = ultimoPaqueteNodo2;

  String macOrigen = macToString(ultimaMacOrigen);
  String mov = d.movimiento_alto ? "ALTO" : "BAJO";
  String fix = d.gps_fix ? "SI" : "NO";

  Serial.println();
  Serial.println("====================================");
  Serial.println("PAQUETE RECIBIDO DEL NODO 2");
  Serial.println("====================================");

  Serial.print("MAC origen: ");
  Serial.println(macOrigen);

  Serial.print("Node ID: ");
  Serial.println(d.node_id);

  Serial.print("Secuencia: ");
  Serial.println(d.seq);

  Serial.println("--- MPU6050 ---");

  Serial.print("Acc X: ");
  Serial.print(d.acc_x, 3);
  Serial.println(" g");

  Serial.print("Acc Y: ");
  Serial.print(d.acc_y, 3);
  Serial.println(" g");

  Serial.print("Acc Z: ");
  Serial.print(d.acc_z, 3);
  Serial.println(" g");

  Serial.print("Gyro X: ");
  Serial.print(d.gyro_x, 2);
  Serial.println(" deg/s");

  Serial.print("Gyro Y: ");
  Serial.print(d.gyro_y, 2);
  Serial.println(" deg/s");

  Serial.print("Gyro Z: ");
  Serial.print(d.gyro_z, 2);
  Serial.println(" deg/s");

  Serial.print("Movimiento: ");
  Serial.println(mov);

  Serial.println("--- GPS ---");

  Serial.print("Fix GPS: ");
  Serial.println(fix);

  Serial.print("Satelites: ");
  Serial.println(d.gps_sats);

  Serial.print("Latitud: ");
  Serial.println(d.latitud, 6);

  Serial.print("Longitud: ");
  Serial.println(d.longitud, 6);

  Serial.print("Altitud: ");
  Serial.print(d.altitud_m, 2);
  Serial.println(" m");

  Serial.print("Velocidad: ");
  Serial.print(d.velocidad_kmph, 2);
  Serial.println(" km/h");

  Serial.print("Total paquetes Nodo 2: ");
  Serial.println(contadorPaquetesNodo2);

  Serial.println("====================================");

  if (d.gps_fix) {
    mostrarOLED(
      "RX N2 MPU+GPS",
      "SEQ:" + String(d.seq) + " SAT:" + String(d.gps_sats),
      "AX:" + String(d.acc_x, 2) + " AZ:" + String(d.acc_z, 2),
      "MOV:" + mov,
      "Lat:" + String(d.latitud, 6),
      "Lon:" + String(d.longitud, 6)
    );
  } else {
    mostrarOLED(
      "RX N2 MPU+GPS",
      "SEQ:" + String(d.seq) + " GPS:NO",
      "AX:" + String(d.acc_x, 2) + " AZ:" + String(d.acc_z, 2),
      "MOV:" + mov,
      "Sat:" + String(d.gps_sats),
      "Esperando fix"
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
  Serial.println("NODO 3 - RX NODO 2 MPU + GPS");
  Serial.println("====================================");

  activarVext();

  oled.init();
  oled.clear();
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
// LOOP
// ==========================================================

void loop() {
  if (nuevoDatoNodo2) {
    nuevoDatoNodo2 = false;
    procesarPaqueteNodo2();
  }

  if (paqueteInvalido) {
    paqueteInvalido = false;

    Serial.println();
    Serial.println("Paquete recibido con longitud no esperada.");
    Serial.print("Longitud recibida: ");
    Serial.println(longitudInvalida);
    Serial.print("Longitud esperada: ");
    Serial.println(sizeof(paquete_nodo2_t));
  }

  delay(50);
}