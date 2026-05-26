#include <HardwareSerial.h>

/*
  ==========================================================
  DIAGNOSTICO GPS NEO-6M - NODO 2

  Objetivo:
  - Leer tramas NMEA crudas.
  - Identificar si hay GGA, RMC y GSV.
  - Ver si el GPS reporta satélites visibles.
  - Ver si tiene fix o no.

  Conexión:
  GPS TX -> GPIO33
  GPS GND -> GND
  GPS VCC -> 5V o 3.3V según módulo

  Monitor Serial:
  115200 baudios
  ==========================================================
*/

#define GPS_RX_PIN 33
#define GPS_TX_PIN -1

HardwareSerial GPSserial(1);

String linea = "";

unsigned long charsGPS = 0;
unsigned long lineasGPS = 0;
unsigned long ultimoResumen = 0;

int ggaFixQuality = -1;
int ggaSatsUsed = -1;
float ggaHDOP = -1.0;
float ggaAltitud = 0.0;

int gsvSatsView = -1;
String rmcStatus = "?";

String ultimaGGA = "";
String ultimaRMC = "";
String ultimaGSV = "";

String campoNMEA(String trama, int indice) {
  int campoActual = 0;
  int inicio = 0;

  for (int i = 0; i <= trama.length(); i++) {
    if (i == trama.length() || trama.charAt(i) == ',') {
      if (campoActual == indice) {
        return trama.substring(inicio, i);
      }
      campoActual++;
      inicio = i + 1;
    }
  }

  return "";
}

void analizarTrama(String trama) {
  if (trama.startsWith("$GPGGA") || trama.startsWith("$GNGGA")) {
    ultimaGGA = trama;

    String fix = campoNMEA(trama, 6);
    String sats = campoNMEA(trama, 7);
    String hdop = campoNMEA(trama, 8);
    String alt = campoNMEA(trama, 9);

    ggaFixQuality = fix.toInt();
    ggaSatsUsed = sats.toInt();
    ggaHDOP = hdop.toFloat();
    ggaAltitud = alt.toFloat();
  }

  if (trama.startsWith("$GPRMC") || trama.startsWith("$GNRMC")) {
    ultimaRMC = trama;

    // Campo 2: A = válido, V = no válido
    rmcStatus = campoNMEA(trama, 2);
  }

  if (trama.startsWith("$GPGSV") || trama.startsWith("$GNGSV")) {
    ultimaGSV = trama;

    // Campo 3: satélites visibles
    String satsView = campoNMEA(trama, 3);
    gsvSatsView = satsView.toInt();
  }
}

void imprimirResumen() {
  Serial.println();
  Serial.println("====================================");
  Serial.println("RESUMEN DIAGNOSTICO GPS");
  Serial.println("====================================");

  Serial.print("Caracteres recibidos: ");
  Serial.println(charsGPS);

  Serial.print("Lineas NMEA recibidas: ");
  Serial.println(lineasGPS);

  Serial.print("RMC Status: ");
  Serial.print(rmcStatus);
  Serial.println("  (A = valido, V = sin fix)");

  Serial.print("GGA Fix Quality: ");
  Serial.print(ggaFixQuality);
  Serial.println("  (0 = sin fix, 1 = GPS fix)");

  Serial.print("Satelites usados GGA: ");
  Serial.println(ggaSatsUsed);

  Serial.print("Satelites visibles GSV: ");
  Serial.println(gsvSatsView);

  Serial.print("HDOP: ");
  Serial.println(ggaHDOP);

  Serial.print("Altitud GGA: ");
  Serial.print(ggaAltitud);
  Serial.println(" m");

  Serial.println("------------------------------------");
  Serial.println("Interpretacion:");

  if (charsGPS == 0) {
    Serial.println("No llegan datos. Revisar TX/RX, GND, baudios o alimentacion.");
  } else if (gsvSatsView <= 0 && ggaSatsUsed <= 0) {
    Serial.println("El GPS envia datos, pero no ve satelites. Problema de ubicacion/antena.");
  } else if (gsvSatsView > 0 && ggaFixQuality == 0) {
    Serial.println("El GPS ve satelites, pero aun no tiene fix. Necesita mejor cielo/tiempo.");
  } else if (ggaFixQuality >= 1 && rmcStatus == "A") {
    Serial.println("GPS con fix valido. Ya deberia entregar latitud/longitud.");
  } else {
    Serial.println("GPS activo, esperando mejores condiciones para fix.");
  }

  Serial.println("------------------------------------");

  Serial.println("Ultima GGA:");
  Serial.println(ultimaGGA);

  Serial.println("Ultima RMC:");
  Serial.println(ultimaRMC);

  Serial.println("Ultima GSV:");
  Serial.println(ultimaGSV);

  Serial.println("====================================");
}

void setup() {
  Serial.begin(115200);
  delay(1500);

  Serial.println();
  Serial.println("====================================");
  Serial.println("DIAGNOSTICO GPS NEO-6M");
  Serial.println("====================================");
  Serial.println("GPS TX -> GPIO33");
  Serial.println("Baudios GPS: 9600");
  Serial.println("Monitor Serial: 115200");
  Serial.println("====================================");

  GPSserial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
}

void loop() {
  while (GPSserial.available()) {
    char c = GPSserial.read();
    charsGPS++;

    Serial.write(c);

    if (c == '\n') {
      lineasGPS++;
      linea.trim();

      if (linea.startsWith("$GP") || linea.startsWith("$GN")) {
        analizarTrama(linea);
      }

      linea = "";
    } else if (c != '\r') {
      linea += c;

      if (linea.length() > 130) {
        linea = "";
      }
    }
  }

  if (millis() - ultimoResumen >= 5000) {
    ultimoResumen = millis();
    imprimirResumen();
  }
}