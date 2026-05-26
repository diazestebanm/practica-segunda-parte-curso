/**
 * @file Nodo3_RX_Nodo3_FINAL_ALERTAS_DISPLAY_CORREGIDO.ino
 * @brief Nodo 3 del sistema IoT ADL: receptor ESP-NOW, gateway HTTP y gestión de alertas en pantalla.
 *
 * Este programa corresponde al Nodo 3 del sistema de monitoreo de actividades de la vida diaria.
 * Sus responsabilidades principales son:
 * - Conectarse a una red WiFi para comunicarse con el backend local.
 * - Recibir paquetes ESP-NOW provenientes del Nodo 1 y Nodo 2.
 * - Enviar al servidor un registro conjunto con los datos diferenciados de ambos nodos.
 * - Consultar el último estado calculado por el backend.
 * - Controlar LEDs físicos de alerta.
 * - Mostrar en la pantalla integrada los eventos requeridos por el docente:
 *   conexión inicial, recepción de datos, envío al servidor y mensajes de alerta.
 *
 * @note Los LEDs funcionan como salidas físicas, pero no se muestran en la pantalla.
 * @note La lógica de pantalla prioriza las alertas temporales sobre los mensajes normales.
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <esp_now.h>
#include <esp_arduino_version.h>
#include "HT_SSD1306Wire.h"
// ==========================================================
// NODO 3 - RECEPTOR ESPNOW
//Recibe datos reales del Nodo 2:

  //- MPU6050: acelerómetro y giroscopio
  //- GPS: fix, latitud, longitud, altitud, velocidad, satélites

  //Si el GPS no tiene fix, el Nodo 2 enviará fix_gps = 0.
  //==========================================================
//

// ==========================================================
// WIFI DEL NODO 3
// ==========================================================

/** @brief Nombre de la red WiFi utilizada por el Nodo 3. */
const char* WIFI_SSID = "conexionesp";
/** @brief Contraseña de la red WiFi utilizada por el Nodo 3. */
const char* WIFI_PASS = "brenda2605";
/** @brief Endpoint usado para consultar el último estado de alertas del backend. */
const char* SERVER_ULTIMO_ESTADO = "http:// 10.239.236.73:3000/api/iot/nodo3/ultimo-estado";
/** @brief Endpoint usado para enviar registros consolidados al backend. */
const char* SERVER_REGISTROS = "http:// 10.239.236.73:3000/api/iot/registros";
// ==========================================================
// LEDS DE ALERTA
// ==========================================================

#define LED_PULSO       4
#define LED_SPO2        5
#define LED_MOVIMIENTO  6
// ==========================================================
// display HELTEC
// ==========================================================

#ifndef SDA_display
#define SDA_display 17
#endif

#ifndef SCL_display
#define SCL_display 18
#endif

#ifndef RST_display
#define RST_display 21
#endif

#ifndef Vext
#define Vext 36
#endif

SSD1306Wire display(
  0x3C,
  100000,
  SDA_display,
  SCL_display,
  GEOMETRY_128_64,
  RST_display
);

// ==========================================================
// ESTRUCTURA DEL PAQUETE DEL NODO 2
// ==========================================================

/**
 * @struct paquete_nodo2_t
 * @brief Paquete recibido desde el Nodo 2 por ESP-NOW.
 *
 * Contiene mediciones del MPU6050 y del GPS Ublox NEO-6M.
 * El primer campo es node_id, utilizado para identificar el origen del paquete.
 */
typedef struct {
  uint8_t node_id; /**< Identificador del nodo. Para Nodo 2 debe valer 2. */
  uint32_t seq;   /**< Número de secuencia del paquete enviado. */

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



/**
 * @struct paquete_nodo1_t
 * @brief Paquete recibido desde el Nodo 1 por ESP-NOW.
 *
 * Contiene variables de IMU, saturación de oxígeno y pulso. La estructura
 * debe coincidir con el paquete definido en el firmware del Nodo 1.
 */
typedef struct {
  uint8_t node_id;          // Identificador del nodo. Nodo 1 = 1
  uint32_t seq;             // Número de secuencia

  float acc_x;              // Aceleración eje X [g]
  float acc_y;              // Aceleración eje Y [g]
  float acc_z;              // Aceleración eje Z [g]

  float gyro_x;             // Giroscopio eje X [deg/s]
  float gyro_y;             // Giroscopio eje Y [deg/s]
  float gyro_z;             // Giroscopio eje Z [deg/s]

  float spo2;               // SpO2 [%] enviado por Nodo 1 en offset 32
  float reservado_float_1;  // Reservado por compatibilidad. Nodo 1 lo envía en 0.
  float bpm;                // Pulso [BPM] enviado por Nodo 1 en offset 40

  uint8_t reservado_u8_1;   // Reservado por compatibilidad. Nodo 1 lo envía en 0.

  uint8_t gps_fix;          // Nodo 1 no tiene GPS: siempre 0
  uint8_t gps_sats;         // Nodo 1 no tiene GPS: siempre 0

  double latitud;           // Nodo 1 no tiene GPS: siempre 0.0
  double longitud;          // Nodo 1 no tiene GPS: siempre 0.0

  float altitud_m;          // Nodo 1 no tiene GPS: siempre 0.0
  float velocidad_kmph;     // Nodo 1 no tiene GPS: siempre 0.0
} paquete_nodo1_t;

static_assert(sizeof(paquete_nodo1_t) == sizeof(paquete_nodo2_t),
              "Nodo 1 y Nodo 2 deben conservar el mismo tamano de paquete para este receptor.");
static_assert(sizeof(paquete_nodo1_t) == 72,
              "El paquete compatible del Nodo 1 debe medir 72 bytes en ESP32.");

// ==========================================================
// VARIABLES
// ==========================================================

String ipNodo3 = "Sin IP";
String macNodo3 = "Sin MAC";
int canalWiFi = 0;
int rssiWiFi = 0;
volatile bool nuevoDatoNodo1 = false;
volatile bool nuevoDatoNodo2 = false;
volatile bool paqueteInvalido = false;

// ==========================================================
// TEMPORIZADORES DE CONSULTA Y ENVÍO AL SERVIDOR
// ==========================================================

// Tiempo para consultar el último estado del servidor.
// Esta consulta actualiza los LEDs.
unsigned long ultimoTiempoConsultaServidor = 0;
const unsigned long INTERVALO_CONSULTA_SERVIDOR = 10000; // 10 segundos, alineado con las muestras

// Tiempo para enviar registros al servidor.
// El requerimiento pide envío cada 10 segundos.
unsigned long ultimoTiempoEnvioServidor = 0;
const unsigned long INTERVALO_ENVIO_SERVIDOR = 10000; // 10 segundos

int longitudInvalida = 0;


paquete_nodo1_t ultimoPaqueteNodo1;
paquete_nodo2_t ultimoPaqueteNodo2;

bool hayDatoNodo1 = false;
bool hayDatoNodo2 = false;

unsigned long ultimoRxNodo1 = 0;
unsigned long ultimoRxNodo2 = 0;

uint32_t contadorPaquetesNodo1 = 0;
uint32_t contadorPaquetesNodo2 = 0;

uint8_t ultimaMacOrigen[6] = {0};

// ==========================================================
// CONTROL DE PANTALLA display Y ALERTAS VISUALES
// ==========================================================
// 1) pantallas temporales de eventos durante 3 s,
// 2) pantallas normales rotativas cada 5 s,
// 3) alertas prioritarias que suspenden las demás pantallas.

unsigned long ultimoCambioPantalla = 0;
const unsigned long INTERVALO_PANTALLA_NORMAL = 10000; // pantallas normales más lentas

unsigned long inicioPantallaTemporal = 0;
const unsigned long DURACION_PANTALLA_TEMPORAL = 7000; // RX/POST visibles por más tiempo

bool pantallaTemporalActiva = false;
uint8_t pantallaNormalActual = 0;

// Último estado consultado desde el servidor. Solo se usa para mostrarlo
// de forma ordenada; los LEDs físicos siguen actualizándose igual.
bool ledPulsoActual = false;
bool ledSpo2Actual = false;
bool ledMovimientoActual = false;

bool alertaPulsoServidor = false;
bool alertaSpo2Servidor = false;
bool alertaMovimientoServidor = false;

int ultimoPulsoServidor = 0;
int ultimoSpo2Servidor = 0;
int ultimoCodigoHttpServidor = 0;

String ultimoEstadoPost = "Sin POST";
String ultimoDetallePost = "";
String ultimoEstadoServidor = "Sin consulta";

// Alertas temporales exigidas por el requerimiento.
// Se evalúan con muestras de 10 s aproximadamente, porque ese es el periodo
// de envío de datos de los nodos.
bool alertaPulsoPantalla = false;
bool alertaSpo2Pantalla = false;
bool alertaMovimientoPantalla = false;

uint8_t muestrasPulsoAlto = 0;
uint8_t muestrasSpo2Alto = 0;
uint8_t muestrasMovimientoAlto = 0;

uint8_t muestrasPulsoNormalParaQuitar = 0;
uint8_t muestrasSpo2NormalParaQuitar = 0;
uint8_t muestrasMovimientoBajoParaQuitar = 0;

// Umbrales visuales por defecto. La decisión principal de LEDs se conserva
// desde el backend; estos valores son para cumplir la lógica de mensajes display.
// Si luego se consultan umbrales en el Nodo 3, se reemplazan por los del servidor.
const float UMBRAL_PULSO_MAX_display = 100.0;
const float UMBRAL_SPO2_MAX_display = 100.0;
const float UMBRAL_MOVIMIENTO_MAX_display = 1.2;

// Cantidad de muestras equivalentes al tiempo pedido por el docente.
const uint8_t MUESTRAS_PULSO_1_MIN = 6;      // 6 muestras x 10 s = 60 s
const uint8_t MUESTRAS_SPO2_2_MIN = 12;      // 12 muestras x 10 s = 120 s
const uint8_t MUESTRAS_MOV_30_SEG = 3;       // 3 muestras x 10 s = 30 s

const uint8_t MUESTRAS_PULSO_NORMAL_QUITAR = 3;
const uint8_t MUESTRAS_SPO2_NORMAL_QUITAR = 5;
const uint8_t MUESTRAS_MOV_BAJO_QUITAR = 2;


// ==========================================================
// display
// ==========================================================
/**
 * @brief Activa la alimentación externa Vext de la tarjeta Heltec.
 *
 * La pantalla OLED integrada requiere que Vext esté habilitado antes de inicializar
 * el controlador de visualización.
 */

void activarVext() {
  pinMode(Vext, OUTPUT);
  digitalWrite(Vext, LOW);
  delay(200);
}
/**
 * @brief Muestra hasta seis líneas de texto en la pantalla integrada.
 * @param l1 Línea 1.
 * @param l2 Línea 2.
 * @param l3 Línea 3.
 * @param l4 Línea 4.
 * @param l5 Línea 5.
 * @param l6 Línea 6.
 *
 * Esta función centraliza la escritura sobre el display para mantener
 * un formato uniforme en todos los mensajes del Nodo 3.
 */

void mostrardisplay(String l1, String l2, String l3, String l4, String l5, String l6) {
  display.clear();

  display.setTextAlignment(TEXT_ALIGN_LEFT);
  display.setFont(ArialMT_Plain_10);

  display.drawString(0, 0,  l1);
  display.drawString(0, 10, l2);
  display.drawString(0, 20, l3);
  display.drawString(0, 30, l4);
  display.drawString(0, 40, l5);
  display.drawString(0, 50, l6);

  display.display();
}
/**
 * @brief Muestra un mensaje temporal en pantalla.
 *
 * Los mensajes temporales se usan para eventos como recepción de paquetes
 * o envío exitoso al servidor. No deben tener prioridad sobre las alertas.
 */


void mostrardisplayTemporal(String l1, String l2, String l3, String l4, String l5, String l6) {
  pantallaTemporalActiva = true;
  inicioPantallaTemporal = millis();
  mostrardisplay(l1, l2, l3, l4, l5, l6);
}
/**
 * @brief Calcula el índice de movimiento de un nodo usando acelerómetro y giroscopio.
 * @param ax Aceleración en X expresada en g.
 * @param ay Aceleración en Y expresada en g.
 * @param az Aceleración en Z expresada en g.
 * @param gx Velocidad angular en X expresada en grados/s.
 * @param gy Velocidad angular en Y expresada en grados/s.
 * @param gz Velocidad angular en Z expresada en grados/s.
 * @return Índice de movimiento estimado.
 *
 * El cálculo usa magnitud dinámica del acelerómetro, removiendo la gravedad,
 * y una contribución ponderada del giroscopio para detectar rotaciones bruscas.
 */

float calcularMovimientoNodo(
  float ax, float ay, float az,
  float gx, float gy, float gz
) {
  float movAcc = abs(sqrt(ax * ax + ay * ay + az * az) - 1.0);
  float movGyro = sqrt(gx * gx + gy * gy + gz * gz);

  return movAcc + 0.02 * movGyro;
}
/**
 * @brief Estima el movimiento actual del sistema a partir de Nodo 1 y Nodo 2.
 * @return Mayor índice de movimiento detectado entre los nodos disponibles.
 *
 * Se utiliza el máximo entre ambos nodos para evitar exagerar el movimiento
 * por suma acumulada y para que un único nodo con movimiento alto pueda activar la alerta.
 */

float estimarMovimientoActual() {
  float movNodo1 = 0.0;
  float movNodo2 = 0.0;

  if (hayDatoNodo1) {
    movNodo1 = calcularMovimientoNodo(
      ultimoPaqueteNodo1.acc_x,
      ultimoPaqueteNodo1.acc_y,
      ultimoPaqueteNodo1.acc_z,
      ultimoPaqueteNodo1.gyro_x,
      ultimoPaqueteNodo1.gyro_y,
      ultimoPaqueteNodo1.gyro_z
    );
  }

  if (hayDatoNodo2) {
    movNodo2 = calcularMovimientoNodo(
      ultimoPaqueteNodo2.acc_x,
      ultimoPaqueteNodo2.acc_y,
      ultimoPaqueteNodo2.acc_z,
      ultimoPaqueteNodo2.gyro_x,
      ultimoPaqueteNodo2.gyro_y,
      ultimoPaqueteNodo2.gyro_z
    );
  }

  return max(movNodo1, movNodo2);
}
/**
 * @brief Evalúa las alertas temporales que deben mostrarse en pantalla.
 *
 * Implementa la lógica solicitada en el requerimiento:
 * - Pulso alto sostenido por más de 1 minuto.
 * - SpO2 alta sostenida por más de 2 minutos.
 * - Alto nivel de movimiento sostenido por más de 30 segundos.
 *
 * También controla las condiciones de salida de cada alerta.
 */

void evaluarAlertasTemporalesPantalla() {
  /*
    Esta función se llama una vez por ciclo de registro/consulta al servidor
    (aprox. cada 10 s). Por eso los conteos equivalen a:
    - 6 muestras  = 1 minuto para pulso
    - 12 muestras = 2 minutos para SpO2
    - 3 muestras  = 30 segundos para movimiento
  */

  // --------- ALERTA DE PULSO ---------
  bool pulsoAlto = false;

  // Fuente principal: alerta calculada por backend con umbrales de MongoDB.
  if (alertaPulsoServidor) {
    pulsoAlto = true;
  }

  // Fuente local de respaldo: comparación directa con umbral por defecto.
  if (hayDatoNodo1 && ultimoPaqueteNodo1.bpm > UMBRAL_PULSO_MAX_display) {
    pulsoAlto = true;
  }

  if (pulsoAlto) {
    muestrasPulsoAlto++;
    muestrasPulsoNormalParaQuitar = 0;

    if (muestrasPulsoAlto >= MUESTRAS_PULSO_1_MIN) {
      alertaPulsoPantalla = true;
    }
  } else if (hayDatoNodo1 || ultimoPulsoServidor > 0) {
    muestrasPulsoAlto = 0;

    if (alertaPulsoPantalla) {
      muestrasPulsoNormalParaQuitar++;

      if (muestrasPulsoNormalParaQuitar >= MUESTRAS_PULSO_NORMAL_QUITAR) {
        alertaPulsoPantalla = false;
        muestrasPulsoNormalParaQuitar = 0;
      }
    }
  }

  // --------- ALERTA DE OXIGENACIÓN ---------
  bool spo2Alto = false;

  // Fuente principal: alerta calculada por backend con umbrales de MongoDB.
  if (alertaSpo2Servidor) {
    spo2Alto = true;
  }

  // Fuente local de respaldo: comparación directa con umbral por defecto.
  if (hayDatoNodo1 && ultimoPaqueteNodo1.spo2 > UMBRAL_SPO2_MAX_display) {
    spo2Alto = true;
  }

  if (spo2Alto) {
    muestrasSpo2Alto++;
    muestrasSpo2NormalParaQuitar = 0;

    if (muestrasSpo2Alto >= MUESTRAS_SPO2_2_MIN) {
      alertaSpo2Pantalla = true;
    }
  } else if (hayDatoNodo1 || ultimoSpo2Servidor > 0) {
    muestrasSpo2Alto = 0;

    if (alertaSpo2Pantalla) {
      muestrasSpo2NormalParaQuitar++;

      if (muestrasSpo2NormalParaQuitar >= MUESTRAS_SPO2_NORMAL_QUITAR) {
        alertaSpo2Pantalla = false;
        muestrasSpo2NormalParaQuitar = 0;
      }
    }
  }

  // --------- ALERTA DE MOVIMIENTO ---------
  float movimientoEstimado = estimarMovimientoActual();
  bool movimientoAlto = false;

  // Fuente principal: alerta calculada por backend con umbrales de MongoDB.
  if (alertaMovimientoServidor) {
    movimientoAlto = true;
  }

  // Fuente secundaria: bandera que ya viene clasificada desde el Nodo 2.
  if (hayDatoNodo2 && ultimoPaqueteNodo2.movimiento_alto) {
    movimientoAlto = true;
  }

  // Fuente local de respaldo: cálculo con acelerómetro dinámico + giroscopio.
  if (movimientoEstimado > UMBRAL_MOVIMIENTO_MAX_display) {
    movimientoAlto = true;
  }

  Serial.print("MOV DISPLAY -> valor: ");
  Serial.print(movimientoEstimado, 3);
  Serial.print(" | umbral local: ");
  Serial.print(UMBRAL_MOVIMIENTO_MAX_display, 3);
  Serial.print(" | backend: ");
  Serial.print(alertaMovimientoServidor ? "ALTO" : "NORMAL");
  Serial.print(" | flag N2: ");
  Serial.print((hayDatoNodo2 && ultimoPaqueteNodo2.movimiento_alto) ? "SI" : "NO");
  Serial.print(" | alto final: ");
  Serial.print(movimientoAlto ? "SI" : "NO");
  Serial.print(" | muestras alto: ");
  Serial.print(muestrasMovimientoAlto);
  Serial.print(" | muestras bajo: ");
  Serial.print(muestrasMovimientoBajoParaQuitar);
  Serial.print(" | alerta pantalla: ");
  Serial.println(alertaMovimientoPantalla ? "SI" : "NO");

  if (movimientoAlto) {
    muestrasMovimientoAlto++;
    muestrasMovimientoBajoParaQuitar = 0;

    if (muestrasMovimientoAlto >= MUESTRAS_MOV_30_SEG) {
      alertaMovimientoPantalla = true;
    }
  } else {
    muestrasMovimientoAlto = 0;

    if (alertaMovimientoPantalla) {
      muestrasMovimientoBajoParaQuitar++;

      if (muestrasMovimientoBajoParaQuitar >= MUESTRAS_MOV_BAJO_QUITAR) {
        alertaMovimientoPantalla = false;
        muestrasMovimientoBajoParaQuitar = 0;
      }
    }
  }
}
/**
 * @brief Muestra las alertas activas con prioridad sobre cualquier otra pantalla.
 * @return true si existe al menos una alerta activa; false en caso contrario.
 *
 * Si varias alertas ocurren simultáneamente, la pantalla muestra los mensajes
 * correspondientes al mismo tiempo según el espacio disponible.
 */

bool mostrarAlertasPrioritariasdisplay() {
  if (!alertaPulsoPantalla && !alertaSpo2Pantalla && !alertaMovimientoPantalla) {
    return false;
  }

  String l1 = "=== ALERTAS ===";
  String l2 = "";
  String l3 = "";
  String l4 = "";
  String l5 = "";
  String l6 = "";

  if (alertaPulsoPantalla) {
    l2 = "ALERTA PULSO";
    l3 = "Pulso: " + String(hayDatoNodo1 ? ultimoPaqueteNodo1.bpm : 0, 1);
  }

  if (alertaSpo2Pantalla) {
    if (l2 == "") {
      l2 = "ALERTA OXIGENACION";
      l3 = "SpO2: " + String(hayDatoNodo1 ? ultimoPaqueteNodo1.spo2 : 0, 1);
    } else {
      l4 = "ALERTA OXIGENACION";
      l5 = "SpO2: " + String(hayDatoNodo1 ? ultimoPaqueteNodo1.spo2 : 0, 1);
    }
  }

  if (alertaMovimientoPantalla) {
    if (l4 == "") {
      l4 = "ALTO NIVEL MOVIM";
    } else {
      l6 = "MOVIMIENTO ALTO";
    }
  }

  mostrardisplay(l1, l2, l3, l4, l5, l6);
  return true;
}
/**
 * @brief Muestra la pantalla normal rotativa del Nodo 3.
 *
 * Esta pantalla solo se presenta cuando no hay alertas prioritarias activas.
 */

void mostrarPantallaNormaldisplay() {
  switch (pantallaNormalActual) {

    case 0:
      mostrardisplay(
        "NODO 3 - WIFI",
        "IP: " + ipNodo3,
        "Canal: " + String(canalWiFi),
        "RSSI: " + String(rssiWiFi),
        ultimoEstadoServidor,
        ultimoEstadoPost
      );
      break;

    case 1:
      mostrardisplay(
        "RX NODO 1",
        "SEQ: " + String(hayDatoNodo1 ? ultimoPaqueteNodo1.seq : 0),
        "Pulso: " + String(hayDatoNodo1 ? ultimoPaqueteNodo1.bpm : 0, 1),
        "SpO2: " + String(hayDatoNodo1 ? ultimoPaqueteNodo1.spo2 : 0, 1),
        "Mov: " + String(estimarMovimientoActual(), 2),
        "Datos recibidos"
      );
      break;

    case 2:
      mostrardisplay(
        "RX NODO 2",
        "SEQ: " + String(hayDatoNodo2 ? ultimoPaqueteNodo2.seq : 0),
        "GPS: " + String((hayDatoNodo2 && ultimoPaqueteNodo2.gps_fix) ? "OK" : "NO"),
        "Lat: " + String(hayDatoNodo2 ? ultimoPaqueteNodo2.latitud : 0, 4),
        "Vel: " + String(hayDatoNodo2 ? ultimoPaqueteNodo2.velocidad_kmph : 0, 1),
        "Datos recibidos"
      );
      break;

    default:
      mostrardisplay(
        "ENVIO SERVIDOR",
        ultimoEstadoPost,
        ultimoDetallePost,
        "N1: " + String(hayDatoNodo1 ? "OK" : "NO"),
        "N2: " + String(hayDatoNodo2 ? "OK" : "NO"),
        "POST cada 10 s"
      );
      pantallaNormalActual = 0;
      return;
  }

  pantallaNormalActual++;

  if (pantallaNormalActual > 3) {
    pantallaNormalActual = 0;
  }
}
/**
 * @brief Actualiza la pantalla de acuerdo con la prioridad de mensajes.
 *
 * La prioridad es:
 * 1. Alertas de requerimiento.
 * 2. Mensajes temporales de eventos.
 * 3. Pantallas normales rotativas.
 */

void actualizarPantalladisplay() {
  if (mostrarAlertasPrioritariasdisplay()) {
    pantallaTemporalActiva = false;
    return;
  }

  if (pantallaTemporalActiva) {
    if (millis() - inicioPantallaTemporal < DURACION_PANTALLA_TEMPORAL) {
      return;
    }

    pantallaTemporalActiva = false;
  }

  if (millis() - ultimoCambioPantalla >= INTERVALO_PANTALLA_NORMAL) {
    ultimoCambioPantalla = millis();
    mostrarPantallaNormaldisplay();
  }
}

// ==========================================================
// UTILIDADES
// ==========================================================
/**
 * @brief Convierte una dirección MAC a una cadena legible.
 * @param mac Dirección MAC de 6 bytes.
 * @return Cadena con formato hexadecimal separado por dos puntos.
 */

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
/**
 * @brief Conecta el Nodo 3 a la red WiFi configurada.
 *
 * Esta conexión permite al Nodo 3 enviar registros al backend y consultar
 * el estado calculado por el servidor. También determina el canal WiFi usado
 * para la comunicación ESP-NOW.
 */

void conectarWiFi() {
  Serial.println();
  Serial.println("==== CONEXION WIFI NODO 3 ====");

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  delay(500);

  Serial.print("MAC WiFi STA: ");
  Serial.println(WiFi.macAddress());

  Serial.print("Conectando a: ");
  Serial.println(WIFI_SSID);

  WiFi.begin(WIFI_SSID, WIFI_PASS);

  unsigned long inicio = millis();
  const unsigned long tiempoMaximo = 30000;


  while (WiFi.status() != WL_CONNECTED && millis() - inicio < tiempoMaximo) {
    delay(1000);

    Serial.print("Estado WiFi: ");
    Serial.println(WiFi.status());
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("WIFI CONECTADO");
    Serial.print("IP Nodo 3: ");
    Serial.println(WiFi.localIP());
    Serial.print("Canal WiFi: ");
    Serial.println(WiFi.channel());
    Serial.print("RSSI: ");
    Serial.println(WiFi.RSSI());

    ipNodo3 = WiFi.localIP().toString();
    macNodo3 = WiFi.macAddress();
    canalWiFi = WiFi.channel();
    rssiWiFi = WiFi.RSSI();

    mostrardisplay(
      "WIFI OK",
      "IP Nodo 3:",
      WiFi.localIP().toString(),
      "Canal: " + String(WiFi.channel()),
      "",
      ""
    );
  } else {
    Serial.println("NO CONECTO A WIFI");
    Serial.print("Estado final: ");
    Serial.println(WiFi.status());

    mostrardisplay(
      "WIFI ERROR",
      "No conectado",
      "Revise red",
      "o clave",
      "",
      ""
    );
  }
}

// ==========================================================
// PROCESAR PAQUETE
// ==========================================================
/**
 * @brief Procesa y muestra en pantalla el último paquete recibido del Nodo 2.
 *
 * Presenta datos de acelerómetro, giroscopio y GPS recibidos por ESP-NOW.
 */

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
    mostrardisplayTemporal(
      "RX N2 MPU+GPS",
      "SEQ:" + String(d.seq) + " SAT:" + String(d.gps_sats),
      "AX:" + String(d.acc_x, 2) + " AZ:" + String(d.acc_z, 2),
      "MOV:" + mov,
      "Lat:" + String(d.latitud, 6),
      "Lon:" + String(d.longitud, 6)
    );
  } else {
    mostrardisplayTemporal(
      "RX N2 MPU+GPS",
      "SEQ:" + String(d.seq) + " GPS:NO",
      "AX:" + String(d.acc_x, 2) + " AZ:" + String(d.acc_z, 2),
      "MOV:" + mov,
      "Sat:" + String(d.gps_sats),
      "Esperando fix"
    );
  }
}
/**
 * @brief Procesa y muestra en pantalla el último paquete recibido del Nodo 1.
 *
 * Presenta datos de acelerómetro, giroscopio, SpO2 y pulso recibidos por ESP-NOW.
 */

void procesarPaqueteNodo1() {
  paquete_nodo1_t d = ultimoPaqueteNodo1;

  Serial.println();
  Serial.println("====================================");
  Serial.println("PAQUETE RECIBIDO DEL NODO 1");
  Serial.println("====================================");

  Serial.print("Node ID: ");
  Serial.println(d.node_id);

  Serial.print("Secuencia: ");
  Serial.println(d.seq);

  Serial.print("BPM: ");
  Serial.println(d.bpm);

  Serial.print("SpO2: ");
  Serial.print(d.spo2, 1);
  Serial.println(" %");

  Serial.print("SpO2 offset compatible: ");
  Serial.println("32");

  Serial.print("BPM offset compatible: ");
  Serial.println("40");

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

  Serial.print("GPS Nodo 1: ");
  Serial.println("NO APLICA");

  Serial.print("Paquete fisiologico plausible: ");
  Serial.println((d.bpm > 0 && d.spo2 > 0) ? "SI" : "NO");

  Serial.print("Total paquetes Nodo 1: ");
  Serial.println(contadorPaquetesNodo1);

  Serial.println("====================================");

  mostrardisplayTemporal(
    "RX NODO 1",
    "SEQ:" + String(d.seq),
    "BPM:" + String(d.bpm),
    "SpO2:" + String(d.spo2, 1),
    "AX:" + String(d.acc_x, 2) + " AZ:" + String(d.acc_z, 2),
    "Formato N1 OK"
  );
}
/**
 * @brief Configura los GPIO asociados a los LEDs de alerta.
 *
 * Los LEDs se controlan físicamente, pero su estado no se muestra en la pantalla
 * ni en el dashboard, por decisión de diseño del proyecto.
 */



void iniciarLeds() {
  pinMode(LED_PULSO, OUTPUT);
  pinMode(LED_SPO2, OUTPUT);
  pinMode(LED_MOVIMIENTO, OUTPUT);

  digitalWrite(LED_PULSO, LOW);
  digitalWrite(LED_SPO2, LOW);
  digitalWrite(LED_MOVIMIENTO, LOW);
}
/**
 * @brief Consulta al backend el último estado de alertas calculado.
 *
 * Esta función obtiene el último estado almacenado en el servidor y lo usa
 * para actualizar variables internas y los LEDs físicos.
 */

void consultarUltimoEstadoServidor() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("No hay WiFi. No se consulta servidor.");

    digitalWrite(LED_PULSO, LOW);
    digitalWrite(LED_SPO2, LOW);
    digitalWrite(LED_MOVIMIENTO, LOW);

    return;
  }

  HTTPClient http;

  Serial.println();
  Serial.println("Consultando ultimo estado del servidor...");
  Serial.println(SERVER_ULTIMO_ESTADO);

  http.begin(SERVER_ULTIMO_ESTADO);

  int codigoHttp = http.GET();

  if (codigoHttp == 200) {
    String respuesta = http.getString();

    Serial.println("Respuesta servidor:");
    Serial.println(respuesta);

    StaticJsonDocument<1024> doc;

    DeserializationError error = deserializeJson(doc, respuesta);

    if (error) {
      Serial.print("Error interpretando JSON: ");
      Serial.println(error.c_str());
      http.end();
      return;
    }

    bool ledPulso = doc["leds"]["ledPulso"] | false;
    bool ledSpo2 = doc["leds"]["ledSpo2"] | false;
    bool ledMovimiento = doc["leds"]["ledMovimiento"] | false;

    bool alertaPulso = doc["alertas"]["pulso"] | false;
    bool alertaSpo2 = doc["alertas"]["spo2"] | false;
    bool alertaMovimiento = doc["alertas"]["movimiento"] | false;

    int pulso = doc["nodo1"]["pulso"] | 0;
    int spo2 = doc["nodo1"]["spo2"] | 0;

    digitalWrite(LED_PULSO, ledPulso ? HIGH : LOW);
    digitalWrite(LED_SPO2, ledSpo2 ? HIGH : LOW);
    digitalWrite(LED_MOVIMIENTO, ledMovimiento ? HIGH : LOW);

    Serial.println("Estado LEDs actualizado:");
    Serial.print("LED Pulso: ");
    Serial.println(ledPulso ? "ON" : "OFF");

    Serial.print("LED SpO2: ");
    Serial.println(ledSpo2 ? "ON" : "OFF");

    Serial.print("LED Movimiento: ");
    Serial.println(ledMovimiento ? "ON" : "OFF");

    ledPulsoActual = ledPulso;
    ledSpo2Actual = ledSpo2;
    ledMovimientoActual = ledMovimiento;

    alertaPulsoServidor = alertaPulso;
    alertaSpo2Servidor = alertaSpo2;
    alertaMovimientoServidor = alertaMovimiento;

    ultimoPulsoServidor = pulso;
    ultimoSpo2Servidor = spo2;
    ultimoEstadoServidor = "Servidor OK";

    // Con las alertas ya actualizadas desde el backend, se evalúan los
    // conteos temporales exigidos para los mensajes de pantalla.
    evaluarAlertasTemporalesPantalla();
  } else {
    Serial.print("Error HTTP consultando servidor. Codigo: ");
    Serial.println(codigoHttp);

    ultimoCodigoHttpServidor = codigoHttp;
    ultimoEstadoServidor = "Error HTTP:" + String(codigoHttp);

    mostrardisplayTemporal(
      "ERROR SERVIDOR",
      "HTTP: " + String(codigoHttp),
      "Revisar IP/puerto",
      "Backend Docker",
      "",
      ""
    );
  }

  http.end();
}

// ==========================================================
// CALLBACK ESP-NOW
// ==========================================================

#if ESP_ARDUINO_VERSION_MAJOR >= 3
/**
 * @brief Callback ejecutado automáticamente al recibir datos por ESP-NOW.
 *
 * Identifica si el paquete proviene del Nodo 1 o del Nodo 2 mediante node_id,
 * copia el contenido recibido y activa banderas para su procesamiento en el loop.
 */

void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
  if (len < 1) {
    longitudInvalida = len;
    paqueteInvalido = true;
    return;
  }

  uint8_t nodeId = incomingData[0];

  // Paquete del Nodo 1
  if (nodeId == 1 && len == sizeof(paquete_nodo1_t)) {
    memcpy(&ultimoPaqueteNodo1, incomingData, sizeof(ultimoPaqueteNodo1));
    memcpy(ultimaMacOrigen, info->src_addr, 6);

    hayDatoNodo1 = true;
    ultimoRxNodo1 = millis();
    contadorPaquetesNodo1++;
    nuevoDatoNodo1 = true;

    return;
  }

  // Paquete del Nodo 2
  if (nodeId == 2 && len == sizeof(paquete_nodo2_t)) {
    memcpy(&ultimoPaqueteNodo2, incomingData, sizeof(ultimoPaqueteNodo2));
    memcpy(ultimaMacOrigen, info->src_addr, 6);

    hayDatoNodo2 = true;
    ultimoRxNodo2 = millis();
    contadorPaquetesNodo2++;
    nuevoDatoNodo2 = true;

    return;
  }

  // Si no coincide con Nodo 1 ni Nodo 2
  longitudInvalida = len;
  paqueteInvalido = true;
}

#else
/**
 * @brief Callback ejecutado automáticamente al recibir datos por ESP-NOW.
 *
 * Identifica si el paquete proviene del Nodo 1 o del Nodo 2 mediante node_id,
 * copia el contenido recibido y activa banderas para su procesamiento en el loop.
 */

void OnDataRecv(const uint8_t *mac_addr, const uint8_t *incomingData, int len) {
  if (len < 1) {
    longitudInvalida = len;
    paqueteInvalido = true;
    return;
  }

  uint8_t nodeId = incomingData[0];

  // Paquete del Nodo 1
  if (nodeId == 1 && len == sizeof(paquete_nodo1_t)) {
    memcpy(&ultimoPaqueteNodo1, incomingData, sizeof(ultimoPaqueteNodo1));
    memcpy(ultimaMacOrigen, mac_addr, 6);

    hayDatoNodo1 = true;
    ultimoRxNodo1 = millis();
    contadorPaquetesNodo1++;
    nuevoDatoNodo1 = true;

    return;
  }

  // Paquete del Nodo 2
  if (nodeId == 2 && len == sizeof(paquete_nodo2_t)) {
    memcpy(&ultimoPaqueteNodo2, incomingData, sizeof(ultimoPaqueteNodo2));
    memcpy(ultimaMacOrigen, mac_addr, 6);

    hayDatoNodo2 = true;
    ultimoRxNodo2 = millis();
    contadorPaquetesNodo2++;
    nuevoDatoNodo2 = true;

    return;
  }

  // Si no coincide con Nodo 1 ni Nodo 2
  longitudInvalida = len;
  paqueteInvalido = true;
}

#endif
// ==========================================================
// INICIAR ESP-NOW
// ==========================================================
/**
 * @brief Inicializa ESP-NOW como receptor en el Nodo 3.
 *
 * Registra el callback de recepción y deja al Nodo 3 esperando paquetes
 * provenientes de Nodo 1 y Nodo 2.
 */

void iniciarEspNow() {
  if (esp_now_init() != ESP_OK) {
    Serial.println("ERROR: No se pudo inicializar ESP-NOW.");

    mostrardisplayTemporal(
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
  Serial.println("Esperando datos de Nodo 1 y Nodo 2...");
  Serial.print("Canal WiFi actual: ");
  Serial.println(WiFi.channel());

  mostrardisplayTemporal(
    "ESP-NOW OK",
    "RX Nodo 1 y Nodo 2",
    "Canal: " + String(WiFi.channel()),
    "WiFi + Backend",
    "",
    ""
  );
}
// ==========================================================
// SETUP
// ==========================================================
/**
 * @brief Envía al backend el registro actual consolidado de Nodo 1 y Nodo 2.
 *
 * Construye un documento JSON con los últimos datos válidos recibidos por ESP-NOW
 * y lo envía mediante HTTP POST al endpoint de registros del servidor.
 */
void enviarRegistroServidorActual() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("No hay WiFi. No se envia registro al servidor.");
    return;
  }

  StaticJsonDocument<2048> doc;

  /*
    Si ya llegó al menos un dato real por ESP-NOW desde Nodo 1 o Nodo 2,
    se considera que no es modo prueba.
  */
  doc["modoPrueba"] = !(hayDatoNodo1 || hayDatoNodo2);

  // ======================================================
  // DATOS DEL NODO 1
  // ======================================================
  JsonObject nodo1 = doc.createNestedObject("nodo1");

  if (hayDatoNodo1) {
    nodo1["disponible"] = true;

    nodo1["accX"] = ultimoPaqueteNodo1.acc_x;
    nodo1["accY"] = ultimoPaqueteNodo1.acc_y;
    nodo1["accZ"] = ultimoPaqueteNodo1.acc_z;

    nodo1["gyroX"] = ultimoPaqueteNodo1.gyro_x;
    nodo1["gyroY"] = ultimoPaqueteNodo1.gyro_y;
    nodo1["gyroZ"] = ultimoPaqueteNodo1.gyro_z;

    nodo1["spo2"] = ultimoPaqueteNodo1.spo2;
    nodo1["pulso"] = ultimoPaqueteNodo1.bpm;

    nodo1["irPromedio"] = ultimoPaqueteNodo1.reservado_float_1;
    nodo1["calidadSenal"] = ultimoPaqueteNodo1.reservado_u8_1;
    nodo1["contacto"] = false;
    nodo1["resultadoValido"] = (ultimoPaqueteNodo1.bpm > 0 && ultimoPaqueteNodo1.spo2 > 0);
  } else {
    nodo1["disponible"] = false;
  }

  // ======================================================
  // DATOS DEL NODO 2
  // ======================================================
  JsonObject nodo2 = doc.createNestedObject("nodo2");

  if (hayDatoNodo2) {
    nodo2["disponible"] = true;

    nodo2["accX"] = ultimoPaqueteNodo2.acc_x;
    nodo2["accY"] = ultimoPaqueteNodo2.acc_y;
    nodo2["accZ"] = ultimoPaqueteNodo2.acc_z;

    nodo2["gyroX"] = ultimoPaqueteNodo2.gyro_x;
    nodo2["gyroY"] = ultimoPaqueteNodo2.gyro_y;
    nodo2["gyroZ"] = ultimoPaqueteNodo2.gyro_z;

    nodo2["latitud"] = ultimoPaqueteNodo2.latitud;
    nodo2["longitud"] = ultimoPaqueteNodo2.longitud;
    nodo2["altitud"] = ultimoPaqueteNodo2.altitud_m;
    nodo2["velocidad"] = ultimoPaqueteNodo2.velocidad_kmph;
  } else {
    nodo2["disponible"] = false;
  }

  String cuerpoJson;
  serializeJson(doc, cuerpoJson);

  HTTPClient http;

  Serial.println();
  Serial.println("====================================");
  Serial.println("ENVIANDO REGISTRO ACTUAL AL SERVIDOR");
  Serial.println("====================================");
  Serial.println(SERVER_REGISTROS);
  Serial.println(cuerpoJson);

  http.begin(SERVER_REGISTROS);
  http.addHeader("Content-Type", "application/json");

  int codigoHttp = http.POST(cuerpoJson);

  if (codigoHttp > 0) {
    String respuesta = http.getString();

    Serial.print("Codigo HTTP POST: ");
    Serial.println(codigoHttp);

    Serial.println("Respuesta POST:");
    Serial.println(respuesta);

    if (codigoHttp == 201) {
      Serial.println("Registro enviado y guardado en MongoDB.");

      String textoNodo1 = hayDatoNodo1
                            ? "N1 BPM:" + String(ultimoPaqueteNodo1.bpm)
                            : "N1:NO";

      String textoNodo2 = hayDatoNodo2
                            ? "N2 GPS:" + String(ultimoPaqueteNodo2.gps_fix ? "SI" : "NO")
                            : "N2:NO";

      ultimoEstadoPost = "POST OK";
      ultimoDetallePost = textoNodo1 + " " + textoNodo2;

      mostrardisplayTemporal(
        "POST OK",
        "Registro enviado",
        "N1:" + String(hayDatoNodo1 ? "SI" : "NO") +
          " N2:" + String(hayDatoNodo2 ? "SI" : "NO"),
        textoNodo1,
        textoNodo2,
        ""
      );
    } else {
      Serial.println("El servidor respondio, pero no con codigo 201.");

      ultimoEstadoPost = "POST ERROR";
      ultimoDetallePost = "Codigo:" + String(codigoHttp);

      mostrardisplayTemporal(
        "POST ERROR",
        "Codigo: " + String(codigoHttp),
        "Servidor respondio",
        "pero no guardo",
        "",
        ""
      );
    }
  } else {
    Serial.print("Error enviando POST. Codigo: ");
    Serial.println(codigoHttp);

    ultimoEstadoPost = "POST ERROR";
    ultimoDetallePost = "HTTP:" + String(codigoHttp);

    mostrardisplayTemporal(
      "POST ERROR",
      "No se envio",
      "Revise backend",
      "HTTP: " + String(codigoHttp),
      "",
      ""
    );
  }

  http.end();
}
/**
 * @brief Función de inicialización principal de Arduino.
 *
 * Configura comunicación serial, pantalla, LEDs, WiFi y ESP-NOW.
 */

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("====================================");
  Serial.println("NODO 3 - RX NODO 2 MPU + GPS");
  Serial.println("====================================");

  activarVext();

  display.init();
  display.clear();
  display.flipScreenVertically();
  display.init();
  display.clear();
  display.flipScreenVertically();

iniciarLeds();

conectarWiFi();

iniciarEspNow();
  mostrardisplayTemporal(
    "NODO 3",
    "Inicializando...",
    "display OK",
    "WiFi + ESP-NOW",
    "",
    ""
  );

  delay(1000);
}

// ==========================================================
// LOOP
// ==========================================================
/**
 * @brief Bucle principal del Nodo 3.
 *
 * Procesa paquetes recibidos, envía registros al servidor, consulta estado del backend
 * y actualiza la pantalla respetando la prioridad de alertas.
 */

void loop() {
  if (nuevoDatoNodo1) {
    nuevoDatoNodo1 = false;
    procesarPaqueteNodo1();
  }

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
    Serial.print("Longitud esperada Nodo 1: ");
    Serial.println(sizeof(paquete_nodo1_t));
    Serial.print("Longitud esperada Nodo 2: ");
    Serial.println(sizeof(paquete_nodo2_t));
  }

  if (millis() - ultimoTiempoEnvioServidor >= INTERVALO_ENVIO_SERVIDOR) {
    ultimoTiempoEnvioServidor = millis();
    enviarRegistroServidorActual();
  }

  if (millis() - ultimoTiempoConsultaServidor >= INTERVALO_CONSULTA_SERVIDOR) {
    ultimoTiempoConsultaServidor = millis();
    consultarUltimoEstadoServidor();
  }

  actualizarPantalladisplay();

  delay(50);
}
