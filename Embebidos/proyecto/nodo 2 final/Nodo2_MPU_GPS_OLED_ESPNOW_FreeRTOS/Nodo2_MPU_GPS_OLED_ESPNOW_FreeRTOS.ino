#include <Wire.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_arduino_version.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <TinyGPSPlus.h>
#include <math.h>
#include <string.h>

/*
  ==========================================================
  NODO 2 - MPU6050 + GPS + OLED + ESPNOW + FreeRTOS

  Cambios frente a la versión anterior:
  1. Se elimina la clasificación ALTO/BAJO movimiento.
     - Ya no se calcula movimientoAlto.
     - El campo movimiento_alto se conserva en el paquete solo
       para no romper compatibilidad con el receptor actual del Nodo 3.
       Se envía siempre en 0.

  2. OLED:
     - Ya no muestra solo resumen.
     - Muestra páginas rotativas:
       Página 1: acelerómetro
       Página 2: giroscopio
       Página 3: GPS
       Página 4: estado de envío
     - Valores en pantalla con 1 decimal.
     - En serial y paquete se conservan datos completos.

  3. FreeRTOS:
     - TaskGPS: procesa GPS continuamente.
     - TaskMPU: toma ventana MPU cada 10 s.
     - TaskRadio: envía por ESP-NOW cuando hay ventana lista.
     - TaskOLED: actualiza la pantalla por páginas.

  Hardware:
  OLED integrada:
  - SDA GPIO17
  - SCL GPIO18
  - Librería Adafruit SSD1306

  MPU6050:
  - SDA GPIO41
  - SCL GPIO42
  - AD0 GND
  - Dirección 0x68 normalmente

  GPS:
  - GPS TX -> GPIO33

  ESPNOW:
  - Ajusta CANAL_ESPNOW al canal WiFi actual del Nodo 3.
  ==========================================================
*/

// ==========================================================
// DATOS DEL NODO 3
// ==========================================================

// OJO: dejé la MAC que venía en tu archivo funcional.
// Si cambias de Nodo 3, actualiza esta MAC.
uint8_t MAC_NODO3[] = {0x48, 0xCA, 0x43, 0xB5, 0xAC, 0xB8};

// OJO: este canal debe coincidir con el canal WiFi que muestra el Nodo 3.
// Si Nodo 3 dice canal 1, pon 1. Si dice canal 6, pon 6.
const int CANAL_ESPNOW = 11 ;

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

const float ACC_SCALE = 16384.0;  // ±2g
const float GYRO_SCALE = 131.0;   // ±250 °/s

const int NUM_MUESTRAS = 50;
const int TIEMPO_ENTRE_MUESTRAS_MS = 40;

// ==========================================================
// GPS
// ==========================================================

#define GPS_RX_PIN 33
#define GPS_TX_PIN -1

HardwareSerial GPSserial(1);
TinyGPSPlus gps;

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

  /*
    Campo conservado por compatibilidad con el receptor Nodo 3 actual.
    Ya no se calcula ALTO/BAJO movimiento en este código.
    Se envía siempre 0.
  */
  uint8_t movimiento_alto;

  uint8_t gps_fix;
  uint8_t gps_sats;

  double latitud;
  double longitud;

  float altitud_m;
  float velocidad_kmph;
} paquete_nodo2_t;

// ==========================================================
// VARIABLES COMPARTIDAS ENTRE TAREAS
// ==========================================================

DatosMPU datosPromedio = {0};
paquete_nodo2_t paquete;

float accMagProm = 0.0;
float accMagStd = 0.0;
float gyroMagProm = 0.0;

double gpsLat = 0.0;
double gpsLon = 0.0;
float gpsAlt = 0.0;
float gpsVel = 0.0;
uint8_t gpsSats = 0;
bool gpsFix = false;

uint32_t secuencia = 0;

volatile bool ultimoEnvioOK = false;

char estadoEnvioGlobal[16] = "---";

// FreeRTOS
SemaphoreHandle_t mutexDatos;
SemaphoreHandle_t semEnvio;
QueueHandle_t colaRadio;

// ==========================================================
// OLED
// ==========================================================

void activarVext() {
  pinMode(Vext, OUTPUT);
  digitalWrite(Vext, LOW);
  vTaskDelay(pdMS_TO_TICKS(300));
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

void mostrarOLED6(const char *l1, const char *l2, const char *l3,
                  const char *l4, const char *l5, const char *l6) {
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

void actualizarDatosGPSDesdeTiny() {
  if (gps.location.isValid()) {
    gpsFix = true;
    gpsLat = gps.location.lat();
    gpsLon = gps.location.lng();
  } else {
    gpsFix = false;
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
    gpsSats = (uint8_t)gps.satellites.value();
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

  vTaskDelay(pdMS_TO_TICKS(300));

  if (!detectarMPU()) {
    return false;
  }

  escribirRegistroMPU(MPU_PWR_MGMT_1, 0x00);
  vTaskDelay(pdMS_TO_TICKS(100));

  escribirRegistroMPU(MPU_CONFIG, 0x03);
  escribirRegistroMPU(MPU_GYRO_CONFIG, 0x00);
  escribirRegistroMPU(MPU_ACCEL_CONFIG, 0x00);

  vTaskDelay(pdMS_TO_TICKS(100));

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

  // Temperatura: se leen 2 bytes, no se usan.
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

  for (int i = 0; i < NUM_MUESTRAS; i++) {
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

    vTaskDelay(pdMS_TO_TICKS(TIEMPO_ENTRE_MUESTRAS_MS));
  }

  if (muestrasValidas == 0) {
    return false;
  }

  DatosMPU datosLocales;
  datosLocales.accX = sumaAccX / muestrasValidas;
  datosLocales.accY = sumaAccY / muestrasValidas;
  datosLocales.accZ = sumaAccZ / muestrasValidas;

  datosLocales.gyroX = sumaGyroX / muestrasValidas;
  datosLocales.gyroY = sumaGyroY / muestrasValidas;
  datosLocales.gyroZ = sumaGyroZ / muestrasValidas;

  float accMagLocal = sumaAccMag / muestrasValidas;

  float mediaCuadrados = sumaAccMag2 / muestrasValidas;
  float varianza = mediaCuadrados - (accMagLocal * accMagLocal);

  if (varianza < 0) {
    varianza = 0;
  }

  float accStdLocal = sqrt(varianza);
  float gyroMagLocal = sumaGyroMag / muestrasValidas;

  if (xSemaphoreTake(mutexDatos, pdMS_TO_TICKS(100)) == pdTRUE) {
    datosPromedio = datosLocales;
    accMagProm = accMagLocal;
    accMagStd = accStdLocal;
    gyroMagProm = gyroMagLocal;
    xSemaphoreGive(mutexDatos);
  }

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
  if (semEnvio != NULL) {
    xSemaphoreGive(semEnvio);
  }
}

#else

void OnDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
  ultimoEnvioOK = (status == ESP_NOW_SEND_SUCCESS);
  if (semEnvio != NULL) {
    xSemaphoreGive(semEnvio);
  }
}

#endif

bool iniciarEspNow() {
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setSleep(false);

  WiFi.disconnect(true, true);
  vTaskDelay(pdMS_TO_TICKS(500));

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

void construirPaquete(paquete_nodo2_t &p) {
  if (xSemaphoreTake(mutexDatos, pdMS_TO_TICKS(100)) == pdTRUE) {
    secuencia++;

    p.node_id = 2;
    p.seq = secuencia;

    p.acc_x = datosPromedio.accX;
    p.acc_y = datosPromedio.accY;
    p.acc_z = datosPromedio.accZ;

    p.gyro_x = datosPromedio.gyroX;
    p.gyro_y = datosPromedio.gyroY;
    p.gyro_z = datosPromedio.gyroZ;

    p.acc_mag_prom = accMagProm;
    p.acc_mag_std = accMagStd;
    p.gyro_mag_prom = gyroMagProm;

    // Ya no se hace análisis ALTO/BAJO movimiento.
    p.movimiento_alto = 0;

    p.gps_fix = gpsFix ? 1 : 0;
    p.gps_sats = gpsSats;

    p.latitud = gpsLat;
    p.longitud = gpsLon;
    p.altitud_m = gpsAlt;
    p.velocidad_kmph = gpsVel;

    xSemaphoreGive(mutexDatos);
  }
}

void imprimirPaqueteSerial(const paquete_nodo2_t &p, const char *estadoEnvio) {
  Serial.println();
  Serial.println("====================================");
  Serial.println("ENVIANDO DATOS NODO 2");
  Serial.println("====================================");

  Serial.print("Secuencia: ");
  Serial.println(p.seq);

  Serial.println("--- MPU6050 ---");

  Serial.print("Acc X: ");
  Serial.print(p.acc_x, 1);
  Serial.println(" g");

  Serial.print("Acc Y: ");
  Serial.print(p.acc_y, 1);
  Serial.println(" g");

  Serial.print("Acc Z: ");
  Serial.print(p.acc_z, 1);
  Serial.println(" g");

  Serial.print("Gyro X: ");
  Serial.print(p.gyro_x, 1);
  Serial.println(" deg/s");

  Serial.print("Gyro Y: ");
  Serial.print(p.gyro_y, 1);
  Serial.println(" deg/s");

  Serial.print("Gyro Z: ");
  Serial.print(p.gyro_z, 1);
  Serial.println(" deg/s");

  Serial.print("Acc Mag Prom: ");
  Serial.print(p.acc_mag_prom, 1);
  Serial.println(" g");

  Serial.print("Acc Mag Std: ");
  Serial.print(p.acc_mag_std, 1);
  Serial.println(" g");

  Serial.print("Gyro Mag Prom: ");
  Serial.print(p.gyro_mag_prom, 1);
  Serial.println(" deg/s");

  Serial.println("--- GPS ---");

  Serial.print("Fix GPS: ");
  Serial.println(p.gps_fix ? "SI" : "NO");

  Serial.print("Satelites: ");
  Serial.println(p.gps_sats);

  Serial.print("Latitud: ");
  Serial.println(p.latitud, 6);

  Serial.print("Longitud: ");
  Serial.println(p.longit println(" km/h");

  Serial.print("Estado envio: ");
  Serial.println(estadoEnvio);

  Serial.println("====================================");
}

// ==========================================================
// TAREAS FREERTOS
// ==========================================================

void TaskGPS(void *pvParameters) {
  uint32_t ultimoUpdate = 0;

  while (true) {
    while (GPSserial.available()) {
      char c = GPSserial.read();
      gps.encode(c);
    }

    if (millis() - ultimoUpdate >= 200) {
      ultimoUpdate = millis();

      if (xSemaphoreTake(mutexDatos, pdMS_TO_TICKS(20)) == pdTRUE) {
        actualizarDatosGPSDesdeTiny();
        xSemaphoreGive(mutexDatos);
      }
    }

    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

void TaskMPU(void *pvParameters) {
  TickType_t ultimoDespertar = xTaskGetTickCount();
  const TickType_t periodo = pdMS_TO_TICKS(10000);

  while (true) {
    Serial.println();
    Serial.println("Tomando ventana MPU6050...");

    bool lecturaOK = tomarVentanaMPU();

    if (lecturaOK) {
      uint8_t evento = 1;
      xQueueSend(colaRadio, &evento, 0);
    } else {
      Serial.println("ERROR: No se pudo leer ventana MPU6050.");

      if (xSemaphoreTake(mutexDatos, pdMS_TO_TICKS(100)) == pdTRUE) {
        strncpy(estadoEnvioGlobal, "NO_MPU", sizeof(estadoEnvioGlobal) - 1);
        estadoEnvioGlobal[sizeof(estadoEnvioGlobal) - 1] = '\0';
        xSemaphoreGive(mutexDatos);
      }
    }

    xTaskDelayUntil(&ultimoDespertar, periodo);
  }
}

void TaskRadio(void *pvParameters) {
  uint8_t evento;

  while (true) {
    if (xQueueReceive(colaRadio, &evento, portMAX_DELAY) == pdTRUE) {
      paquete_nodo2_t paqueteLocal = {};
      construirPaquete(paqueteLocal);

      // Vaciar semáforo por si quedó marcado de un envío anterior.
      xSemaphoreTake(semEnvio, 0);

      esp_err_t resultado = esp_now_send(MAC_NODO3, (uint8_t *)&paqueteLocal, sizeof(paqueteLocal));

      char estadoLocal[16] = "ERROR";

      if (resultado != ESP_OK) {
        snprintf(estadoLocal, sizeof(estadoLocal), "ERR:%d", (int)resultado);
      } else {
        if (xSemaphoreTake(semEnvio, pdMS_TO_TICKS(1000)) == pdTRUE) {
          if (ultimoEnvioOK) {
            strncpy(estadoLocal, "OK", sizeof(estadoLocal) - 1);
          } else {
            strncpy(estadoLocal, "FALLO", sizeof(estadoLocal) - 1);
          }
          estadoLocal[sizeof(estadoLocal) - 1] = '\0';
        } else {
          strncpy(estadoLocal, "SIN_ACK", sizeof(estadoLocal) - 1);
          estadoLocal[sizeof(estadoLocal) - 1] = '\0';
        }
      }

      if (xSemaphoreTake(mutexDatos, pdMS_TO_TICKS(100)) == pdTRUE) {
        strncpy(estadoEnvioGlobal, estadoLocal, sizeof(estadoEnvioGlobal) - 1);
        estadoEnvioGlobal[sizeof(estadoEnvioGlobal) - 1] = '\0';
        xSemaphoreGive(mutexDatos);
      }

      imprimirPaqueteSerial(paqueteLocal, estadoLocal);
    }
  }
}

void TaskOLED(void *pvParameters) {
  uint8_t pagina = 0;

  while (true) {
    DatosMPU d;
    double lat;
    double lon;
    float alt;
    float vel;
    uint8_t sats;
    bool fix;
    uint32_t seqLocal;
    char estado[16];

    float accMagLocal;
    float accStdLocal;
    float gyroMagLocal;

    if (xSemaphoreTake(mutexDatos, pdMS_TO_TICKS(100)) == pdTRUE) {
      d = datosPromedio;
      lat = gpsLat;
      lon = gpsLon;
      alt = gpsAlt;
      vel = gpsVel;
      sats = gpsSats;
      fix = gpsFix;
      seqLocal = secuencia;
      strncpy(estado, estadoEnvioGlobal, sizeof(estado) - 1);
      estado[sizeof(estado) - 1] = '\0';

      accMagLocal = accMagProm;
      accStdLocal = accMagStd;
      gyroMagLocal = gyroMagProm;

      xSemaphoreGive(mutexDatos);
    } else {
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }

    char l1[24], l2[24], l3[24], l4[24], l5[24], l6[24];

    if (pagina == 0) {
      snprintf(l1, sizeof(l1), "N2 ACC  SEQ:%lu", (unsigned long)seqLocal);
      snprintf(l2, sizeof(l2), "AX: %.1f g", d.accX);
      snprintf(l3, sizeof(l3), "AY: %.1f g", d.accY);
      snprintf(l4, sizeof(l4), "AZ: %.1f g", d.accZ);
      snprintf(l5, sizeof(l5), "MAG: %.1f g", accMagLocal);
      snprintf(l6, sizeof(l6), "STD: %.1f", accStdLocal);
    } else if (pagina == 1) {
      snprintf(l1, sizeof(l1), "N2 GYRO SEQ:%lu", (unsigned long)seqLocal);
      snprintf(l2, sizeof(l2), "GX: %.1f", d.gyroX);
      snprintf(l3, sizeof(l3), "GY: %.1f", d.gyroY);
      snprintf(l4, sizeof(l4), "GZ: %.1f", d.gyroZ);
      snprintf(l5, sizeof(l5), "GMAG: %.1f", gyroMagLocal);
      snprintf(l6, sizeof(l6), "deg/s");
    } else if (pagina == 2) {
      snprintf(l1, sizeof(l1), "N2 GPS");
      snprintf(l2, sizeof(l2), "Fix:%s Sat:%u", fix ? "SI" : "NO", sats);
      snprintf(l3, sizeof(l3), "Lat: %.1f", lat);
      snprintf(l4, sizeof(l4), "Lon: %.1f", lon);
      snprintf(l5, sizeof(l5), "Alt: %.1f m", alt);
      snprintf(l6, sizeof(l6), "Vel: %.1f km/h", vel);
    } else {
      snprintf(l1, sizeof(l1), "N2 TX ESPNOW");
      snprintf(l2, sizeof(l2), "Estado: %s", estado);
      snprintf(l3, sizeof(l3), "Canal: %d", CANAL_ESPNOW);
      snprintf(l4, sizeof(l4), "SEQ: %lu", (unsigned long)seqLocal);
      snprintf(l5, sizeof(l5), "GPS:%s Sat:%u", fix ? "SI" : "NO", sats);
      snprintf(l6, sizeof(l6), "Cada 10 s");
    }

    mostrarOLED6(l1, l2, l3, l4, l5, l6);

    pagina++;
    if (pagina > 3) {
      pagina = 0;
    }

    vTaskDelay(pdMS_TO_TICKS(1800));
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
  Serial.println("VERSION FREERTOS TASKS");
  Serial.println("====================================");

  mutexDatos = xSemaphoreCreateMutex();
  semEnvio = xSemaphoreCreateBinary();
  colaRadio = xQueueCreate(3, sizeof(uint8_t));

  if (mutexDatos == NULL || semEnvio == NULL || colaRadio == NULL) {
    Serial.println("ERROR: No se pudieron crear recursos FreeRTOS.");
    while (true) {
      delay(1000);
    }
  }

  iniciarOLED();

  mostrarOLED6(
    "NODO 2",
    "OLED OK",
    "Iniciando GPS",
    "GPS TX GPIO33",
    "9600 baudios",
    ""
  );

  GPSserial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);

  vTaskDelay(pdMS_TO_TICKS(1000));

  mostrarOLED6(
    "NODO 2",
    "GPS UART OK",
    "Iniciando MPU",
    "SDA41 SCL42",
    "AD0 a GND",
    ""
  );

  bool mpuOK = iniciarMPU6050();

  if (!mpuOK) {
    mostrarOLED6(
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

  mostrarOLED6(
    "NODO 2",
    "MPU6050 OK",
    "Iniciando",
    "ESP-NOW...",
    "",
    ""
  );

  vTaskDelay(pdMS_TO_TICKS(1000));

  bool espnowOK = iniciarEspNow();

  if (!espnowOK) {
    mostrarOLED6(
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

  mostrarOLED6(
    "NODO 2",
    "Sistema OK",
    "MPU + GPS",
    "OLED + ESPNOW",
    "FreeRTOS",
    ""
  );

  vTaskDelay(pdMS_TO_TICKS(1500));

  // Crear tareas.
  xTaskCreate(TaskGPS,   "TaskGPS",   4096, NULL, 2, NULL);
  xTaskCreate(TaskMPU,   "TaskMPU",   4096, NULL, 3, NULL);
  xTaskCreate(TaskRadio, "TaskRadio", 4096, NULL, 4, NULL);
  xTaskCreate(TaskOLED,  "TaskOLED",  4096, NULL, 1, NULL);
}

// ==========================================================
// LOOP
// ==========================================================

void loop() {
  // El programa real corre en tareas FreeRTOS.
  vTaskDelay(pdMS_TO_TICKS(1000));
}
