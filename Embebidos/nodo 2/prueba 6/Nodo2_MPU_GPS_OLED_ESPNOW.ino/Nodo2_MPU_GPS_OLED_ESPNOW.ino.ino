#include <Wire.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_arduino_version.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <TinyGPSPlus.h>
#include <math.h>

/*
  ==========================================================
  NODO 2 - MPU6050 + GPS + OLED + ESPNOW

  Funciones:
  - Lee MPU6050 por ventana de muestreo.
  - Lee GPS NEO-6M por UART.
  - Si el GPS no tiene fix, envía fix_gps = 0.
  - Muestra datos en OLED.
  - Envía paquete completo al Nodo 3 cada 10 segundos.

  OLED integrada:
  - SDA GPIO17
  - SCL GPIO18
  - Librería Adafruit SSD1306

  MPU6050:
  - SDA GPIO41
  - SCL GPIO42
  - AD0 GND
  - Dirección 0x68

  GPS:
  - GPS TX -> GPIO33

  ESPNOW:
  - Destino Nodo 3
  - MAC Nodo 3: 48:CA:43:3C:55:EC
  - Canal: 1
  ==========================================================
*/

// ==========================================================
// DATOS DEL NODO 3
// ==========================================================

uint8_t MAC_NODO3[] = {0x48, 0xCA, 0x43, 0xB5, 0xAC, 0xB8};
const int CANAL_ESPNOW = 1;             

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
// MPU6050
// ==========================================================

#define MPU_SDA 41
#define MPU_SCL 42

TwoWire I2C_MPU = TwoWire(1);

uint8_t MPU_ADDR = 0x68;

#define MPU_PWR_MGMT_1    0x6B
#define MPU_CONFIG        0x1A
#define MPU_GYRO_CONFIG   0x1B
#define MPU_ACCEL_CONFIG  0x1C
#define MPU_ACCEL_XOUT_H  0x3B

const float ACC_SCALE = 16384.0;
const float GYRO_SCALE = 131.0;

const int NUM_MUESTRAS = 50;
const int TIEMPO_ENTRE_MUESTRAS_MS = 40;

const float UMBRAL_ACC_STD = 0.15;
const float UMBRAL_GYRO_PROM = 20.0;

// ==========================================================
// GPS
// ==========================================================

#define GPS_RX_PIN 33
#define GPS_TX_PIN -1

HardwareSerial GPSserial(1);
TinyGPSPlus gps;

double gpsLat = 0.0;
double gpsLon = 0.0;
float gpsAlt = 0.0;
float gpsVel = 0.0;
uint8_t gpsSats = 0;
bool gpsFix = false;

// ==========================================================
// ESTRUCTURAS
// ==========================================================

struct DatosMPU {
  float accX;
  float accY;
  float accZ;
  float gyroX;
  float gyroY;
  float gyroZ;
};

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

DatosMPU datosPromedio;
paquete_nodo2_t paquete;

float accMagProm = 0.0;
float accMagStd = 0.0;
float gyroMagProm = 0.0;

bool movimientoAlto = false;

uint32_t secuencia = 0;

bool ultimoEnvioOK = false;
bool estadoEnvioActualizado = false;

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
// GPS
// ==========================================================

void procesarGPSDisponible() {
  while (GPSserial.available()) {
    char c = GPSserial.read();
    gps.encode(c);
  }
}

void procesarGPSPor(unsigned long tiempoMs) {
  unsigned long inicio = millis();

  while (millis() - inicio < tiempoMs) {
    procesarGPSDisponible();
    delay(1);
  }
}

void actualizarDatosGPS() {
  procesarGPSDisponible();

  gpsFix = gps.location.isValid();

  if (gpsFix) {
    gpsLat = gps.location.lat();
    gpsLon = gps.location.lng();
  } else {
    gpsLat = 0.0;
    gpsLon = 0.0;
  }

  if (gps.altitude.isValid() && gpsFix) {
    gpsAlt = gps.altitude.meters();
  } else {
    gpsAlt = 0.0;
  }

  if (gps.speed.isValid() && gpsFix) {
    gpsVel = gps.speed.kmph();
  } else {
    gpsVel = 0.0;
  }

  if (gps.satellites.isValid()) {
    gpsSats = gps.satellites.value();
  } else {
    gpsSats = 0;
  }
}

// ==========================================================
// MPU6050
// ==========================================================

bool probarDireccionMPU(uint8_t addr) {
  I2C_MPU.beginTransmission(addr);
  byte error = I2C_MPU.endTransmission();

  return error == 0;
}

bool detectarMPU() {
  Serial.println();
  Serial.println("Escaneando MPU6050...");
  Serial.println("SDA GPIO41 | SCL GPIO42");

  if (probarDireccionMPU(0x68)) {
    MPU_ADDR = 0x68;
    Serial.println("MPU6050 detectado en 0x68.");
    return true;
  }

  if (probarDireccionMPU(0x69)) {
    MPU_ADDR = 0x69;
    Serial.println("MPU6050 detectado en 0x69.");
    return true;
  }

  Serial.println("ERROR: No se detecta MPU6050.");
  return false;
}

void escribirRegistroMPU(uint8_t reg, uint8_t valor) {
  I2C_MPU.beginTransmission(MPU_ADDR);
  I2C_MPU.write(reg);
  I2C_MPU.write(valor);
  I2C_MPU.endTransmission();
}

bool iniciarMPU6050() {
  I2C_MPU.begin(MPU_SDA, MPU_SCL, 100000);
  I2C_MPU.setTimeOut(50);

  delay(300);

  if (!detectarMPU()) {
    return false;
  }

  escribirRegistroMPU(MPU_PWR_MGMT_1, 0x00);
  delay(100);

  escribirRegistroMPU(MPU_CONFIG, 0x03);
  escribirRegistroMPU(MPU_GYRO_CONFIG, 0x00);
  escribirRegistroMPU(MPU_ACCEL_CONFIG, 0x00);

  delay(100);

  if (!probarDireccionMPU(MPU_ADDR)) {
    Serial.println("ERROR: MPU6050 dejo de responder despues de configurar.");
    return false;
  }

  Serial.println("MPU6050 configurado correctamente.");
  return true;
}

bool leerMPU6050(DatosMPU &datos) {
  I2C_MPU.beginTransmission(MPU_ADDR);
  I2C_MPU.write(MPU_ACCEL_XOUT_H);

  if (I2C_MPU.endTransmission(false) != 0) {
    return false;
  }

  int bytesLeidos = I2C_MPU.requestFrom((int)MPU_ADDR, 14, true);

  if (bytesLeidos != 14) {
    return false;
  }

  int16_t rawAccX = (I2C_MPU.read() << 8) | I2C_MPU.read();
  int16_t rawAccY = (I2C_MPU.read() << 8) | I2C_MPU.read();
  int16_t rawAccZ = (I2C_MPU.read() << 8) | I2C_MPU.read();

  I2C_MPU.read();
  I2C_MPU.read();

  int16_t rawGyroX = (I2C_MPU.read() << 8) | I2C_MPU.read();
  int16_t rawGyroY = (I2C_MPU.read() << 8) | I2C_MPU.read();
  int16_t rawGyroZ = (I2C_MPU.read() << 8) | I2C_MPU.read();

  datos.accX = rawAccX / ACC_SCALE;
  datos.accY = rawAccY / ACC_SCALE;
  datos.accZ = rawAccZ / ACC_SCALE;

  datos.gyroX = rawGyroX / GYRO_SCALE;
  datos.gyroY = rawGyroY / GYRO_SCALE;
  datos.gyroZ = rawGyroZ / GYRO_SCALE;

  return true;
}

bool tomarVentanaMPU() {
  DatosMPU muestra;

  float sumaAccX = 0.0;
  float sumaAccY = 0.0;
  float sumaAccZ = 0.0;

  float sumaGyroX = 0.0;
  float sumaGyroY = 0.0;
  float sumaGyroZ = 0.0;

  float sumaAccMag = 0.0;
  float sumaAccMag2 = 0.0;
  float sumaGyroMag = 0.0;

  int muestrasValidas = 0;

  Serial.println();
  Serial.println("Tomando ventana de muestras MPU6050...");

  mostrarOLED(
    "NODO 2",
    "MPU + GPS",
    "Muestreando MPU",
    "GPS leyendo...",
    "Ventana 2 s",
    ""
  );

  for (int i = 0; i < NUM_MUESTRAS; i++) {
    procesarGPSDisponible();

    if (leerMPU6050(muestra)) {
      float accMag = sqrt(
        muestra.accX * muestra.accX +
        muestra.accY * muestra.accY +
        muestra.accZ * muestra.accZ
      );

      float gyroMag = sqrt(
        muestra.gyroX * muestra.gyroX +
        muestra.gyroY * muestra.gyroY +
        muestra.gyroZ * muestra.gyroZ
      );

      sumaAccX += muestra.accX;
      sumaAccY += muestra.accY;
      sumaAccZ += muestra.accZ;

      sumaGyroX += muestra.gyroX;
      sumaGyroY += muestra.gyroY;
      sumaGyroZ += muestra.gyroZ;

      sumaAccMag += accMag;
      sumaAccMag2 += accMag * accMag;
      sumaGyroMag += gyroMag;

      muestrasValidas++;
    }

    procesarGPSPor(TIEMPO_ENTRE_MUESTRAS_MS);
  }

  if (muestrasValidas == 0) {
    return false;
  }

  datosPromedio.accX = sumaAccX / muestrasValidas;
  datosPromedio.accY = sumaAccY / muestrasValidas;
  datosPromedio.accZ = sumaAccZ / muestrasValidas;

  datosPromedio.gyroX = sumaGyroX / muestrasValidas;
  datosPromedio.gyroY = sumaGyroY / muestrasValidas;
  datosPromedio.gyroZ = sumaGyroZ / muestrasValidas;

  accMagProm = sumaAccMag / muestrasValidas;

  float mediaCuadrados = sumaAccMag2 / muestrasValidas;
  float varianza = mediaCuadrados - (accMagProm * accMagProm);

  if (varianza < 0) {
    varianza = 0;
  }

  accMagStd = sqrt(varianza);
  gyroMagProm = sumaGyroMag / muestrasValidas;

  movimientoAlto = (accMagStd > UMBRAL_ACC_STD || gyroMagProm > UMBRAL_GYRO_PROM);

  return true;
}

// ==========================================================
// ESPNOW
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

bool iniciarEspNow() {
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setSleep(false);

  WiFi.disconnect(true, true);
  delay(500);

  esp_wifi_set_channel(CANAL_ESPNOW, WIFI_SECOND_CHAN_NONE);

  Serial.println();
  Serial.println("====================================");
  Serial.println("NODO 2 - ESPNOW TX");
  Serial.println("====================================");
  Serial.print("MAC local Nodo 2: ");
  Serial.println(WiFi.macAddress());
  Serial.print("MAC destino Nodo 3: ");
  Serial.println(macToString(MAC_NODO3));
  Serial.print("Canal ESPNOW: ");
  Serial.println(CANAL_ESPNOW);
  Serial.print("Tamano paquete Nodo 2: ");
  Serial.println(sizeof(paquete_nodo2_t));
  Serial.println("====================================");

  if (esp_now_init() != ESP_OK) {
    Serial.println("ERROR: No se pudo inicializar ESP-NOW.");
    return false;
  }

  esp_now_register_send_cb(OnDataSent);

  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, MAC_NODO3, 6);
  peerInfo.channel = CANAL_ESPNOW;
  peerInfo.encrypt = false;
  peerInfo.ifidx = WIFI_IF_STA;

  if (esp_now_add_peer(&peerInfo) != ESP_OK) {
    Serial.println("ERROR: No se pudo agregar Nodo 3 como peer.");
    return false;
  }

  Serial.println("ESP-NOW listo. Nodo 3 agregado como peer.");
  return true;
}

// ==========================================================
// CREAR Y ENVIAR PAQUETE
// ==========================================================

void crearPaquete() {
  actualizarDatosGPS();

  secuencia++;

  paquete.node_id = 2;
  paquete.seq = secuencia;

  paquete.acc_x = datosPromedio.accX;
  paquete.acc_y = datosPromedio.accY;
  paquete.acc_z = datosPromedio.accZ;

  paquete.gyro_x = datosPromedio.gyroX;
  paquete.gyro_y = datosPromedio.gyroY;
  paquete.gyro_z = datosPromedio.gyroZ;

  paquete.acc_mag_prom = accMagProm;
  paquete.acc_mag_std = accMagStd;
  paquete.gyro_mag_prom = gyroMagProm;

  paquete.movimiento_alto = movimientoAlto ? 1 : 0;

  paquete.gps_fix = gpsFix ? 1 : 0;
  paquete.gps_sats = gpsSats;

  paquete.latitud = gpsLat;
  paquete.longitud = gpsLon;
  paquete.altitud_m = gpsAlt;
  paquete.velocidad_kmph = gpsVel;
}

String enviarPaquete() {
  crearPaquete();

  String mov = movimientoAlto ? "ALTO" : "BAJO";
  String fix = gpsFix ? "SI" : "NO";

  Serial.println();
  Serial.println("====================================");
  Serial.println("ENVIANDO DATOS NODO 2");
  Serial.println("====================================");

  Serial.print("Secuencia: ");
  Serial.println(paquete.seq);

  Serial.println("--- MPU6050 ---");
  Serial.print("Acc X: ");
  Serial.print(paquete.acc_x, 3);
  Serial.println(" g");

  Serial.print("Acc Y: ");
  Serial.print(paquete.acc_y, 3);
  Serial.println(" g");

  Serial.print("Acc Z: ");
  Serial.print(paquete.acc_z, 3);
  Serial.println(" g");

  Serial.print("Gyro X: ");
  Serial.print(paquete.gyro_x, 2);
  Serial.println(" deg/s");

  Serial.print("Gyro Y: ");
  Serial.print(paquete.gyro_y, 2);
  Serial.println(" deg/s");

  Serial.print("Gyro Z: ");
  Serial.print(paquete.gyro_z, 2);
  Serial.println(" deg/s");

  Serial.print("Movimiento: ");
  Serial.println(mov);

  Serial.println("--- GPS ---");
  Serial.print("Fix GPS: ");
  Serial.println(fix);

  Serial.print("Satelites: ");
  Serial.println(paquete.gps_sats);

  Serial.print("Latitud: ");
  Serial.println(paquete.latitud, 6);

  Serial.print("Longitud: ");
  Serial.println(paquete.longitud, 6);

  Serial.print("Altitud: ");
  Serial.print(paquete.altitud_m, 2);
  Serial.println(" m");

  Serial.print("Velocidad: ");
  Serial.print(paquete.velocidad_kmph, 2);
  Serial.println(" km/h");

  estadoEnvioActualizado = false;

  esp_err_t resultado = esp_now_send(MAC_NODO3, (uint8_t *)&paquete, sizeof(paquete));

  if (resultado != ESP_OK) {
    Serial.print("ERROR esp_now_send. Codigo: ");
    Serial.println(resultado);
    return "ERROR";
  }

  unsigned long t0 = millis();

  while (!estadoEnvioActualizado && millis() - t0 < 1000) {
    procesarGPSDisponible();
    delay(10);
  }

  if (!estadoEnvioActualizado) {
    Serial.println("Estado final envio: SIN ACK");
    return "SIN ACK";
  }

  if (ultimoEnvioOK) {
    Serial.println("Estado final envio: OK");
    return "OK";
  } else {
    Serial.println("Estado final envio: FALLO");
    return "FALLO";
  }
}

// ==========================================================
// OLED RESULTADO
// ==========================================================

void mostrarResultadoOLED(String estadoEnvio) {
  if (gpsFix) {
    mostrarOLED(
      "NODO 2 TX OK",
      "SEQ:" + String(secuencia) + " " + estadoEnvio,
      "GPS:SI Sat:" + String(gpsSats),
      "Lat:" + String(gpsLat, 6),
      "Lon:" + String(gpsLon, 6),
      "MOV:" + String(movimientoAlto ? "ALTO" : "BAJO")
    );
  } else {
    mostrarOLED(
      "NODO 2 TX",
      "SEQ:" + String(secuencia) + " " + estadoEnvio,
      "GPS:NO Sat:" + String(gpsSats),
      "AX:" + String(datosPromedio.accX, 2) + " AZ:" + String(datosPromedio.accZ, 2),
      "GZ:" + String(datosPromedio.gyroZ, 1),
      "MOV:" + String(movimientoAlto ? "ALTO" : "BAJO")
    );
  }
}

// ==========================================================
// SETUP
// ==========================================================

void setup() {
  Serial.begin(115200);
  delay(1500);

  Serial.println();
  Serial.println("====================================");
  Serial.println("NODO 2 - MPU + GPS + OLED + ESPNOW");
  Serial.println("====================================");

  iniciarOLED();

  mostrarOLED(
    "NODO 2",
    "OLED OK",
    "Iniciando GPS",
    "GPS TX GPIO33",
    "9600 baudios",
    ""
  );

  GPSserial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);

  delay(1000);

  mostrarOLED(
    "NODO 2",
    "GPS UART OK",
    "Iniciando MPU",
    "SDA41 SCL42",
    "AD0 a GND",
    ""
  );

  bool mpuOK = iniciarMPU6050();

  if (!mpuOK) {
    mostrarOLED(
      "NODO 2",
      "ERROR MPU6050",
      "No detectado",
      "Revisar cables",
      "AD0 a GND",
      ""
    );

    while (true) {
      delay(1000);
    }
  }

  mostrarOLED(
    "NODO 2",
    "MPU6050 OK",
    "Iniciando",
    "ESP-NOW...",
    "",
    ""
  );

  delay(1000);

  bool espnowOK = iniciarEspNow();

  if (!espnowOK) {
    mostrarOLED(
      "NODO 2",
      "ERROR ESPNOW",
      "No inicializa",
      "Revisar MAC",
      "Nodo 3",
      ""
    );

    while (true) {
      delay(1000);
    }
  }

  mostrarOLED(
    "NODO 2",
    "Sistema OK",
    "MPU + GPS",
    "OLED + ESPNOW",
    "Cada 10 s",
    ""
  );

  delay(2000);
}

// ==========================================================
// LOOP
// ==========================================================

void loop() {
  unsigned long inicioCiclo = millis();

  procesarGPSPor(500);

  bool lecturaOK = tomarVentanaMPU();

  procesarGPSPor(300);

  if (lecturaOK) {
    String estadoEnvio = enviarPaquete();
    mostrarResultadoOLED(estadoEnvio);
  } else {
    Serial.println("ERROR: No se pudo leer ventana MPU6050.");

    mostrarOLED(
      "NODO 2",
      "ERROR LECTURA",
      "MPU6050",
      "No envia",
      "",
      ""
    );
  }

  /*
    Mantenemos el ciclo de 10 segundos.
    Durante la espera seguimos procesando GPS para no perder tramas NMEA.
    Más adelante aquí podemos optimizar ahorro de energía.
  */
  while (millis() - inicioCiclo < 10000) {
    procesarGPSDisponible();
    delay(10);
  }
}