#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

/*
  ==========================================================
  NODO 2 - PRUEBA GPS RAW + OLED

  Objetivo:
  - Verificar que el GPS Ublox NEO-6M envía datos por UART.
  - Mostrar tramas NMEA en el monitor serial.
  - Mostrar estado básico en OLED.

  Conexión recomendada:
  GPS TX -> GPIO33 de la LoRa 32
  GPS RX -> GPIO34 de la LoRa 32
  GPS GND -> GND
  GPS VCC -> 3.3V o 5V según módulo

  Nota:
  - Para solo leer el GPS, GPS RX puede quedar sin conectar.
  ==========================================================
*/

// ==========================================================
// OLED ADAFRUIT
// ==========================================================

#define OLED_SDA 17
#define OLED_SCL 18
#define OLED_RST 21

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

#ifndef Vext
#define Vext 36
#endif

Adafruit_SSD1306 oledDisplay(
  SCREEN_WIDTH,
  SCREEN_HEIGHT,
  &Wire,
  OLED_RST
);

// ==========================================================
// GPS UART
// ==========================================================

#define GPS_RX_PIN 33   // Este pin recibe desde TX del GPS
#define GPS_TX_PIN 34   // Este pin enviaría hacia RX del GPS

HardwareSerial GPSserial(1);

// ==========================================================
// VARIABLES
// ==========================================================

String lineaGPS = "";
String ultimaLineaValida = "Sin datos GPS";

unsigned long contadorCaracteres = 0;
unsigned long contadorLineas = 0;
unsigned long ultimoUpdateOLED = 0;

// ==========================================================
// OLED
// ==========================================================

void activarVext() {
  pinMode(Vext, OUTPUT);
  digitalWrite(Vext, LOW);
  delay(300);
}

bool iniciarOLED() {
  activarVext();

  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(100000);

  if (!oledDisplay.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("ERROR: No se pudo iniciar OLED.");
    return false;
  }

  oledDisplay.clearDisplay();
  oledDisplay.setTextSize(1);
  oledDisplay.setTextColor(SSD1306_WHITE);
  oledDisplay.setCursor(0, 0);
  oledDisplay.println("OLED OK");
  oledDisplay.display();

  return true;
}

void mostrarOLED(String l1, String l2, String l3, String l4, String l5, String l6) {
  oledDisplay.clearDisplay();
  oledDisplay.setTextSize(1);
  oledDisplay.setTextColor(SSD1306_WHITE);

  oledDisplay.setCursor(0, 0);
  oledDisplay.println(l1);

  oledDisplay.setCursor(0, 10);
  oledDisplay.println(l2);

  oledDisplay.setCursor(0, 20);
  oledDisplay.println(l3);

  oledDisplay.setCursor(0, 30);
  oledDisplay.println(l4);

  oledDisplay.setCursor(0, 40);
  oledDisplay.println(l5);

  oledDisplay.setCursor(0, 50);
  oledDisplay.println(l6);

  oledDisplay.display();
}

// ==========================================================
// SETUP
// ==========================================================

void setup() {
  Serial.begin(115200);
  delay(1500);

  Serial.println();
  Serial.println("====================================");
  Serial.println("NODO 2 - PRUEBA GPS RAW + OLED");
  Serial.println("====================================");
  Serial.println("Conexion:");
  Serial.println("GPS TX -> GPIO33");
  Serial.println("GPS RX -> GPIO34");
  Serial.println("Baudios GPS: 9600");
  Serial.println("====================================");

  iniciarOLED();

  mostrarOLED(
    "NODO 2 - GPS",
    "Inicializando...",
    "GPS RAW UART",
    "RX GPIO33",
    "TX GPIO34",
    "Baudios 9600"
  );

  delay(1000);

  GPSserial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);

  mostrarOLED(
    "NODO 2 - GPS",
    "Esperando datos",
    "NMEA...",
    "GPS TX -> GPIO33",
    "A cielo abierto",
    ""
  );
}

// ==========================================================
// LOOP
// ==========================================================

void loop() {
  while (GPSserial.available()) {
    char c = GPSserial.read();
    contadorCaracteres++;

    Serial.write(c);

    if (c == '\n') {
      contadorLineas++;

      lineaGPS.trim();

      if (lineaGPS.startsWith("$GP") || lineaGPS.startsWith("$GN")) {
        ultimaLineaValida = lineaGPS;
      }

      lineaGPS = "";
    } else if (c != '\r') {
      lineaGPS += c;

      if (lineaGPS.length() > 120) {
        lineaGPS = "";
      }
    }
  }

  if (millis() - ultimoUpdateOLED >= 1000) {
    ultimoUpdateOLED = millis();

    String resumen = ultimaLineaValida;

    if (resumen.length() > 20) {
      resumen = resumen.substring(0, 20);
    }

    mostrarOLED(
      "NODO 2 - GPS RAW",
      "Chars: " + String(contadorCaracteres),
      "Lineas: " + String(contadorLineas),
      "Ultima trama:",
      resumen,
      "Esperando fix..."
    );
  }
}