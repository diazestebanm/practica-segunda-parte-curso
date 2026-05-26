#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>

/*
  ==========================================================
  NODO 2 - LoRa 32 + OLED + MPU6050
  Versión con doble bus I2C

  OLED integrada:
  - SDA: GPIO17
  - SCL: GPIO18
  - Bus: Wire

  MPU6050:
  - SDA: GPIO41
  - SCL: GPIO42
  - Bus: Wire1
  - AD0: GND
  - Dirección esperada: 0x68

  Esta versión evita el conflicto de la librería Heltec con el MPU6050.
  ==========================================================
*/

// ==========================================================
// OLED INTEGRADA HELTEC USANDO ADAFRUIT SSD1306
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
// MPU6050 EN BUS I2C SEPARADO
// ==========================================================

#define MPU_SDA 41
#define MPU_SCL 42

TwoWire I2C_MPU = TwoWire(1);

uint8_t MPU_ADDR = 0x68;

// Registros MPU6050
#define MPU_PWR_MGMT_1    0x6B
#define MPU_CONFIG        0x1A
#define MPU_GYRO_CONFIG   0x1B
#define MPU_ACCEL_CONFIG  0x1C
#define MPU_ACCEL_XOUT_H  0x3B

const float ACC_SCALE = 16384.0;  // ±2g
const float GYRO_SCALE = 131.0;   // ±250 °/s

// Ventana: 50 muestras * 40 ms = 2 segundos
const int NUM_MUESTRAS = 50;
const int TIEMPO_ENTRE_MUESTRAS_MS = 40;

// Umbrales iniciales para movimiento
const float UMBRAL_ACC_STD = 0.15;
const float UMBRAL_GYRO_PROM = 20.0;

// ==========================================================
// VARIABLES
// ==========================================================

struct DatosMPU {
  float accX;
  float accY;
  float accZ;
  float gyroX;
  float gyroY;
  float gyroZ;
};

DatosMPU datosPromedio;

float accMagProm = 0.0;
float accMagStd = 0.0;
float gyroMagProm = 0.0;

String nivelMovimiento = "BAJO";

// ==========================================================
// FUNCIONES OLED
// ==========================================================

void activarVext() {
  pinMode(Vext, OUTPUT);

  /*
    En la mayoría de Heltec LoRa 32, Vext se activa con LOW.
    Si tu pantalla no enciende, cambia LOW por HIGH.
  */
  digitalWrite(Vext, LOW);
  delay(300);
}

bool iniciarOLED() {
  activarVext();

  // Bus I2C exclusivo para OLED integrada
  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(100000);

  if (!oledDisplay.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("ERROR: No se pudo iniciar OLED en 0x3C.");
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

void mostrarOLED(
  String l1,
  String l2,
  String l3,
  String l4,
  String l5,
  String l6
) {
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
// FUNCIONES MPU6050
// ==========================================================

bool probarDireccionMPU(uint8_t addr) {
  I2C_MPU.beginTransmission(addr);
  byte error = I2C_MPU.endTransmission();

  return error == 0;
}

bool detectarMPU() {
  Serial.println();
  Serial.println("Escaneando MPU6050 en bus Wire1...");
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

  Serial.println("ERROR: No se detecta MPU6050 ni en 0x68 ni en 0x69.");
  return false;
}

void escribirRegistroMPU(uint8_t reg, uint8_t valor) {
  I2C_MPU.beginTransmission(MPU_ADDR);
  I2C_MPU.write(reg);
  I2C_MPU.write(valor);
  I2C_MPU.endTransmission();
}

bool iniciarMPU6050() {
  // Bus I2C exclusivo para MPU6050
  I2C_MPU.begin(MPU_SDA, MPU_SCL, 100000);
  I2C_MPU.setTimeOut(50);

  delay(300);

  if (!detectarMPU()) {
    return false;
  }

  // Despertar MPU6050
  escribirRegistroMPU(MPU_PWR_MGMT_1, 0x00);
  delay(100);

  // Filtro digital básico
  escribirRegistroMPU(MPU_CONFIG, 0x03);

  // Giroscopio ±250 °/s
  escribirRegistroMPU(MPU_GYRO_CONFIG, 0x00);

  // Acelerómetro ±2g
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

  // Temperatura, no usada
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

// ==========================================================
// VENTANA DE MUESTREO
// ==========================================================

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
    "MPU6050",
    "Muestreando...",
    "Ventana: 2 s",
    "Espere...",
    ""
  );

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

    delay(TIEMPO_ENTRE_MUESTRAS_MS);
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

  if (accMagStd > UMBRAL_ACC_STD || gyroMagProm > UMBRAL_GYRO_PROM) {
    nivelMovimiento = "ALTO";
  } else {
    nivelMovimiento = "BAJO";
  }

  return true;
}

// ==========================================================
// IMPRESIÓN SERIAL Y OLED
// ==========================================================

void imprimirDatosSerial() {
  Serial.println();
  Serial.println("====================================");
  Serial.println("NODO 2 - DATOS MPU6050");
  Serial.println("====================================");

  Serial.print("Acc X: ");
  Serial.print(datosPromedio.accX, 3);
  Serial.println(" g");

  Serial.print("Acc Y: ");
  Serial.print(datosPromedio.accY, 3);
  Serial.println(" g");

  Serial.print("Acc Z: ");
  Serial.print(datosPromedio.accZ, 3);
  Serial.println(" g");

  Serial.print("Gyro X: ");
  Serial.print(datosPromedio.gyroX, 2);
  Serial.println(" deg/s");

  Serial.print("Gyro Y: ");
  Serial.print(datosPromedio.gyroY, 2);
  Serial.println(" deg/s");

  Serial.print("Gyro Z: ");
  Serial.print(datosPromedio.gyroZ, 2);
  Serial.println(" deg/s");

  Serial.print("Acc Mag Prom: ");
  Serial.print(accMagProm, 3);
  Serial.println(" g");

  Serial.print("Acc Mag Std: ");
  Serial.print(accMagStd, 3);
  Serial.println(" g");

  Serial.print("Gyro Mag Prom: ");
  Serial.print(gyroMagProm, 2);
  Serial.println(" deg/s");

  Serial.print("Nivel Movimiento: ");
  Serial.println(nivelMovimiento);

  Serial.println("====================================");
}

void mostrarDatosOLED() {
  mostrarOLED(
    "NODO 2 - MPU6050",
    "AX:" + String(datosPromedio.accX, 2) + " AY:" + String(datosPromedio.accY, 2),
    "AZ:" + String(datosPromedio.accZ, 2) + " g",
    "GX:" + String(datosPromedio.gyroX, 1) + " GY:" + String(datosPromedio.gyroY, 1),
    "GZ:" + String(datosPromedio.gyroZ, 1),
    "MOV: " + nivelMovimiento
  );
}

// ==========================================================
// SETUP
// ==========================================================

void setup() {
  Serial.begin(115200);
  delay(1500);

  Serial.println();
  Serial.println("====================================");
  Serial.println("NODO 2 - OLED + MPU6050 DOBLE I2C");
  Serial.println("OLED: GPIO17/GPIO18");
  Serial.println("MPU : GPIO41/GPIO42");
  Serial.println("====================================");

  bool oledOK = iniciarOLED();

  if (oledOK) {
    mostrarOLED(
      "NODO 2",
      "OLED OK",
      "Iniciando MPU",
      "SDA 41 SCL 42",
      "ADDR auto",
      ""
    );
  }

  delay(1000);

  bool mpuOK = iniciarMPU6050();

  if (mpuOK) {
    mostrarOLED(
      "NODO 2",
      "MPU6050 OK",
      "ADDR: 0x" + String(MPU_ADDR, HEX),
      "OLED + MPU OK",
      "Sin conflicto",
      "Listo"
    );

    delay(2000);
  } else {
    mostrarOLED(
      "NODO 2",
      "ERROR MPU6050",
      "No detectado",
      "Revise AD0/GND",
      "SDA41 SCL42",
      ""
    );

    while (true) {
      delay(1000);
    }
  }
}

// ==========================================================
// LOOP
// ==========================================================

void loop() {
  unsigned long inicioCiclo = millis();

  bool lecturaOK = tomarVentanaMPU();

  if (lecturaOK) {
    imprimirDatosSerial();
    mostrarDatosOLED();
  } else {
    Serial.println("ERROR: No se pudo leer ventana del MPU6050.");

    mostrarOLED(
      "NODO 2",
      "ERROR LECTURA",
      "MPU6050",
      "Revise conexion",
      "",
      ""
    );
  }

  // Actualizar cada 10 segundos
  unsigned long duracionCiclo = millis() - inicioCiclo;

  if (duracionCiclo < 10000) {
    delay(10000 - duracionCiclo);
  }
}