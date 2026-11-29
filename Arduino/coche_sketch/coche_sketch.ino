#include <SoftwareSerial.h>
#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

// --- 1. COMUNICACION BLUETOOTH (HC-06 en pines 10 y 11, sin EN ni STATE) ---
const int PIN_BT_RX = 10; // Recibe desde HC-06 TXD
const int PIN_BT_TX = 11; // Envia hacia HC-06 RXD
SoftwareSerial bluetooth(PIN_BT_RX, PIN_BT_TX);

// --- 2. SERVOMOTORES (PCA9685 por I2C en A4/A5) ---
Adafruit_PWMServoDriver pca = Adafruit_PWMServoDriver(0x40);
const int PIN_PCA_OE = 2; // Opcional: LOW habilita PWM, HIGH deshabilita
#define SERVOMIN 150
#define SERVOMAX 600

const int SERVO_BASE   = 0;
const int SERVO_HOMBRO = 1;
const int SERVO_CODO   = 2;
const int SERVO_MUNECA = 3;
const int SERVO_PINZA  = 4;

// --- 3. MOTORES DC (Driver L298N) ---
// Canal A: lado derecho | Canal B: lado izquierdo (invertido)
const int ENA = 3;
const int IN1 = 5;
const int IN2 = 6;

const int ENB = 9;
const int IN3 = A0;
const int IN4 = A1;

// --- 4. SENSORES DE ULTRASONIDO ---
const int TRIG_SENSOR_1 = 7;
const int ECHO_SENSOR_1 = 8;

const int TRIG_SENSOR_2 = 12;
const int ECHO_SENSOR_2 = 13;

// --- 5. PARAMETROS DE NAVEGACION, TAMANO Y CALIBRACION ---
const int UMBRAL_DETECCION_CM = 25;   // Distancia a la que frena para inspeccionar
const int UMBRAL_CAPTURA_CM   = 8;    // Distancia ideal para iniciar rutinaCaptura()
const int UMBRAL_PARED_CM     = 30;   // Lecturas laterales <= este valor indican ancho de pared

const int VEL_AVANCE_BASE = 210;
const int VEL_GIRO_BASE   = 190;
int offsetLadoA = 0; // Ajuste fino PWM lado derecho (-255..255)
int offsetLadoB = 0; // Ajuste fino PWM lado izquierdo (-255..255)

const unsigned long TIEMPO_PASO_LATERAL_MS = 240;
const unsigned long TIEMPO_ESQUIVE_ATRAS_MS = 280;
const unsigned long TIEMPO_ESQUIVE_GIRO_MS  = 420;
const unsigned long TIEMPO_APROX_MS       = 220;
const unsigned long COOLDOWN_BUSQUEDA_MS  = 180;

enum TipoObjeto {
  OBJETO_NINGUNO,
  OBJETO_CANICA,
  OBJETO_PARED
};

bool modoAutonomo = false;
unsigned long ultimoPulsoBusqueda = 0;
bool enPulsoBusqueda = false;

void logBT(const String &msg) {
  bluetooth.println(msg);
}

// --- CONTROL DE VELOCIDAD Y MOVIMIENTO POR LADO ---
void aplicarVelocidad(int pwmDer, int pwmIzq) {
  int finalA = (pwmDer <= 0) ? 0 : constrain(pwmDer + offsetLadoA, 0, 255);
  int finalB = (pwmIzq <= 0) ? 0 : constrain(pwmIzq + offsetLadoB, 0, 255);

  analogWrite(ENA, finalA);
  analogWrite(ENB, finalB);

  logBT("VEL -> Der/A (ENA): " + String(finalA) + " | Izq/B (ENB): " + String(finalB));
}

// Lado A: lado derecho
void moverLadoA(const char* sentido) {
  if (strcmp(sentido, "ADELANTE") == 0) {
    digitalWrite(IN1, HIGH);
    digitalWrite(IN2, LOW);
    logBT("LADO A / DER (IN1/IN2): ADELANTE");
  } else if (strcmp(sentido, "ATRAS") == 0) {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, HIGH);
    logBT("LADO A / DER (IN1/IN2): ATRAS");
  } else {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
    logBT("LADO A / DER (IN1/IN2): DETENIDO");
  }
}

// Lado B: lado izquierdo (invertido)
void moverLadoB(const char* sentido) {
  if (strcmp(sentido, "ADELANTE") == 0) {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, HIGH);
    logBT("LADO B / IZQ (IN3/IN4): ADELANTE [INV]");
  } else if (strcmp(sentido, "ATRAS") == 0) {
    digitalWrite(IN3, HIGH);
    digitalWrite(IN4, LOW);
    logBT("LADO B / IZQ (IN3/IN4): ATRAS [INV]");
  } else {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, LOW);
    logBT("LADO B / IZQ (IN3/IN4): DETENIDO");
  }
}

void detenerMotores() {
  moverLadoA("DETENER");
  moverLadoB("DETENER");
  aplicarVelocidad(0, 0);
}

void avanzar() {
  moverLadoA("ADELANTE");
  moverLadoB("ADELANTE");
  aplicarVelocidad(VEL_AVANCE_BASE, VEL_AVANCE_BASE);
}

void retroceder() {
  moverLadoA("ATRAS");
  moverLadoB("ATRAS");
  aplicarVelocidad(VEL_AVANCE_BASE, VEL_AVANCE_BASE);
}

void girarIzquierda() {
  moverLadoA("ADELANTE");
  moverLadoB("ATRAS");
  aplicarVelocidad(VEL_GIRO_BASE, VEL_GIRO_BASE);
}

void girarDerecha() {
  moverLadoA("ATRAS");
  moverLadoB("ADELANTE");
  aplicarVelocidad(VEL_GIRO_BASE, VEL_GIRO_BASE);
}

// --- LECTURA DE SENSORES ---
long obtenerDistancia(int pinTrig, int pinEcho) {
  digitalWrite(pinTrig, LOW);
  delayMicroseconds(2);
  digitalWrite(pinTrig, HIGH);
  delayMicroseconds(10);
  digitalWrite(pinTrig, LOW);

  long duracion = pulseIn(pinEcho, HIGH, 25000);
  if (duracion == 0) return -1;
  return duracion / 58;
}

long leerDistanciaPrincipal() {
  long d1 = obtenerDistancia(TRIG_SENSOR_1, ECHO_SENSOR_1);
  delay(25);
  long d2 = obtenerDistancia(TRIG_SENSOR_2, ECHO_SENSOR_2);

  if (d1 > 0 && d2 > 0) return min(d1, d2);
  if (d1 > 0) return d1;
  if (d2 > 0) return d2;
  return -1;
}

// --- INSPECCION LATERAL Y DEFINICION DE TAMANO ---
TipoObjeto evaluarTamanoPorMovimientoLateral(long distCentro) {
  logBT("INSPECCION LATERAL: MIDIENDO ANCHO DEL OBJETO");

  // Paso lateral a la izquierda y medicion
  girarIzquierda();
  delay(TIEMPO_PASO_LATERAL_MS);
  detenerMotores();
  delay(60);
  long distIzq = leerDistanciaPrincipal();

  // Regreso al centro y paso lateral a la derecha + medicion
  girarDerecha();
  delay(TIEMPO_PASO_LATERAL_MS);
  detenerMotores();
  delay(60);

  girarDerecha();
  delay(TIEMPO_PASO_LATERAL_MS);
  detenerMotores();
  delay(60);
  long distDer = leerDistanciaPrincipal();

  // Volver aproximadamente al centro
  girarIzquierda();
  delay(TIEMPO_PASO_LATERAL_MS);
  detenerMotores();

  bool detectaIzq = (distIzq > 0 && distIzq <= UMBRAL_PARED_CM);
  bool detectaDer = (distDer > 0 && distDer <= UMBRAL_PARED_CM);
  bool detectaCen = (distCentro > 0 && distCentro <= UMBRAL_PARED_CM);

  logBT("MEDIDAS -> IZQ: " + String(distIzq) + "cm | CEN: " + String(distCentro) + "cm | DER: " + String(distDer) + "cm");

  // Si el objeto sigue presente tanto a la izquierda como a la derecha, se trata de un obstaculo ancho/pared
  if (detectaCen && detectaIzq && detectaDer) {
    logBT("TAMANO: GRANDE (PARED / BLOQUE ANCHO)");
    return OBJETO_PARED;
  }

  // Si es puntual/compacto (visible al frente pero no abarca ambos laterales con amplitud)
  if (detectaCen && !(detectaIzq && detectaDer)) {
    logBT("TAMANO: COMPACTO (POSIBLE CANICA)");
    return OBJETO_CANICA;
  }

  logBT("TAMANO: INDEFINIDO / PERDIDO");
  return OBJETO_NINGUNO;
}

void esquivarPared() {
  logBT("ACCION: ESQUIVANDO PARED");
  retroceder();
  delay(TIEMPO_ESQUIVE_ATRAS_MS);
  detenerMotores();

  girarDerecha();
  delay(TIEMPO_ESQUIVE_GIRO_MS);
  detenerMotores();
}

void buscarCanica() {
  unsigned long ahora = millis();
  if (!enPulsoBusqueda && (ahora - ultimoPulsoBusqueda >= COOLDOWN_BUSQUEDA_MS)) {
    ultimoPulsoBusqueda = ahora;
    enPulsoBusqueda = true;
    logBT("BUSCANDO CANICA -> GIRO");
    girarIzquierda();
  } else if (enPulsoBusqueda && (ahora - ultimoPulsoBusqueda >= 110)) {
    ultimoPulsoBusqueda = ahora;
    enPulsoBusqueda = false;
    detenerMotores();
  }
}

void aproximarObjetivo() {
  logBT("APROXIMANDO A CANICA");
  avanzar();
  delay(TIEMPO_APROX_MS);
  detenerMotores();
}

// --- BRAZO / CAPTURA (PCA9685) ---
void moverServo(int canal, int grados) {
  grados = constrain(grados, 0, 180);
  int pulso = map(grados, 0, 180, SERVOMIN, SERVOMAX);
  pca.setPWM(canal, 0, pulso);
}

void posicionReposo() {
  moverServo(SERVO_BASE, 90);
  moverServo(SERVO_HOMBRO, 45);
  moverServo(SERVO_CODO, 120);
  moverServo(SERVO_MUNECA, 90);
  moverServo(SERVO_PINZA, 0);
}

void rutinaCaptura() {
  logBT("INICIANDO RUTINA DE CAPTURA");
  moverServo(SERVO_PINZA, 0);
  moverServo(SERVO_BASE, 90);
  delay(500);

  moverServo(SERVO_CODO, 150);
  moverServo(SERVO_HOMBRO, 125);
  moverServo(SERVO_MUNECA, 120);
  delay(800);

  moverServo(SERVO_PINZA, 90);
  delay(600);

  moverServo(SERVO_HOMBRO, 45);
  delay(500);
  moverServo(SERVO_CODO, 90);
  moverServo(SERVO_MUNECA, 90);
  delay(600);

  moverServo(SERVO_BASE, 180);
  delay(800);
  moverServo(SERVO_PINZA, 0);
  delay(500);

  posicionReposo();
  delay(600);
  logBT("CAPTURA COMPLETADA");
}

// --- LOGICA PRINCIPAL DE NAVEGACION ---
void ejecutarLogicaNavegacion(long dist) {
  if (dist > 0 && dist <= UMBRAL_DETECCION_CM) {
    enPulsoBusqueda = false;
    detenerMotores();
    logBT("OBJETO DETECTADO A " + String(dist) + " CM -> FRENANDO");

    TipoObjeto tipo = evaluarTamanoPorMovimientoLateral(dist);

    if (tipo == OBJETO_PARED) {
      esquivarPared();
    } else if (tipo == OBJETO_CANICA) {
      long distActual = leerDistanciaPrincipal();
      if (distActual > 0 && distActual <= UMBRAL_CAPTURA_CM) {
        logBT("CANICA EN RANGO DE CAPTURA (" + String(distActual) + " CM)");
        rutinaCaptura();
        modoAutonomo = false;
        detenerMotores();
        logBT("MODO_AUTONOMO_OFF_TRAS_CAPTURA");
      } else {
        aproximarObjetivo();
      }
    } else {
      buscarCanica();
    }
    return;
  }

  // Avance normal mientras no haya deteccion cercana
  enPulsoBusqueda = false;
  avanzar();
}

// --- COMANDOS BLUETOOTH ---
void leerBluetooth() {
  if (bluetooth.available() > 0) {
    char comando = toupper(bluetooth.read());

    switch (comando) {
      case 'A':
        modoAutonomo = true;
        enPulsoBusqueda = false;
        logBT("MODO_AUTONOMO_ON");
        break;

      case 'M':
        modoAutonomo = false;
        enPulsoBusqueda = false;
        detenerMotores();
        logBT("MODO_MANUAL_ON");
        break;

      case 'F': if (!modoAutonomo) avanzar(); break;
      case 'B': if (!modoAutonomo) retroceder(); break;
      case 'L': if (!modoAutonomo) girarIzquierda(); break;
      case 'R': if (!modoAutonomo) girarDerecha(); break;
      case 'S': detenerMotores(); break;

      case 'O': moverServo(SERVO_PINZA, 0); break;
      case 'C': moverServo(SERVO_PINZA, 85); break;
      default: break;
    }
  }
}

void setup() {
  pinMode(PIN_PCA_OE, OUTPUT);
  digitalWrite(PIN_PCA_OE, LOW);

  pinMode(ENA, OUTPUT);
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);

  pinMode(ENB, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);

  pinMode(TRIG_SENSOR_1, OUTPUT);
  pinMode(ECHO_SENSOR_1, INPUT);

  pinMode(TRIG_SENSOR_2, OUTPUT);
  pinMode(ECHO_SENSOR_2, INPUT);

  bluetooth.begin(9600);

  pca.begin();
  pca.setPWMFreq(50);

  posicionReposo();
  detenerMotores();

  logBT("ORQUITA_CLIENTE_LISTO");
}

void loop() {
  leerBluetooth();

  if (modoAutonomo) {
    long dist = leerDistanciaPrincipal();
    ejecutarLogicaNavegacion(dist);
  }

  delay(40);
}