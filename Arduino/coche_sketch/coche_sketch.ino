#include <SoftwareSerial.h>
#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

// --- 1. COMUNICACION BLUETOOTH (HC-06 en pines 10 y 11, sin EN ni STATE) ---
const int PIN_BT_RX = 10; // Recibe desde HC-06 TXD
const int PIN_BT_TX = 11; // Envia hacia HC-06 RXD (con divisor resistivo 1k / 2k a GND)
SoftwareSerial bluetooth(PIN_BT_RX, PIN_BT_TX);

// --- 2. SERVOMOTORES (PCA9685 por I2C en A4/A5) ---
Adafruit_PWMServoDriver pca = Adafruit_PWMServoDriver(0x40);
const int PIN_PCA_OE = 2; // LOW habilita PWM, HIGH deshabilita
#define SERVOMIN 150
#define SERVOMAX 600

const int SERVO_BASE   = 0;
const int SERVO_HOMBRO = 1;
const int SERVO_CODO   = 2;
const int SERVO_MUNECA = 3;
const int SERVO_PINZA  = 4;

const int PINZA_ABIERTA_GRADOS = 0;
const int PINZA_CERRADA_GRADOS = 85;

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

// --- 5. PARAMETROS DE NAVEGACION, PARADA EN X Y CALIBRACION ---
const int UMBRAL_DETECCION_CM    = 28;   // Distancia a la que frena para inspeccionar
const int DISTANCIA_OBJETIVO_CM  = 9;    // Distancia X exacta para detenerse y cerrar pinza
const int DISTANCIA_MIN_PINZA_CM = 4;    // Evita agarrar si ya se paso demasiado cerca
const int UMBRAL_PARED_CM        = 35;   // Lecturas laterales <= este valor indican pared/bloque ancho

const int VEL_AVANCE_BASE = 200;
const int VEL_GIRO_BASE   = 195;
int offsetLadoA = 0; // Ajuste fino PWM lado derecho (-255..255)
int offsetLadoB = 0; // Ajuste fino PWM lado izquierdo (-255..255)

// Giro lateral ampliado para cubrir mayor angulo hacia izquierda y derecha
const unsigned long TIEMPO_GIRO_AMPLIO_MS    = 380; // Paso de giro amplio hacia cada lado
const unsigned long PAUSA_ASENTAMIENTO_MS    = 140; // Pausa para estabilizar chasis y ecos tras girar
const unsigned long TIEMPO_ESQUIVE_ATRAS_MS  = 280;
const unsigned long TIEMPO_ESQUIVE_GIRO_MS   = 460;
const unsigned long TIEMPO_APROX_MS          = 180;
const unsigned long COOLDOWN_BUSQUEDA_MS     = 170;
const unsigned long PULSO_BUSQUEDA_MS        = 150;
const unsigned long INTERVALO_TELEMETRIA_MS  = 350;

enum TipoObjeto {
  OBJETO_NINGUNO,
  OBJETO_CANICA,
  OBJETO_PARED
};

bool modoAutonomo = false;
unsigned long ultimoPulsoBusqueda = 0;
bool enPulsoBusqueda = false;
unsigned long ultimaTelemetria = 0;

long ultimaDistS1 = -1;
long ultimaDistS2 = -1;
long ultimaDistActiva = -1;
String ultimoEstado = "INICIO";

void logBT(const String &msg) {
  bluetooth.println(msg);
}

void reportarTelemetria(bool forzar = false) {
  unsigned long ahora = millis();
  if (!forzar && (ahora - ultimaTelemetria < INTERVALO_TELEMETRIA_MS)) {
    return;
  }
  ultimaTelemetria = ahora;

  String linea = "TELEMETRIA;MODO:";
  linea += (modoAutonomo ? "AUTO" : "MAN");
  linea += ";S1:" + String(ultimaDistS1);
  linea += ";S2:" + String(ultimaDistS2);
  linea += ";DIST:" + String(ultimaDistActiva);
  linea += ";ESTADO:" + ultimoEstado;
  logBT(linea);
}

// --- CONTROL DE VELOCIDAD Y MOVIMIENTO POR LADO ---
void aplicarVelocidad(int pwmDer, int pwmIzq) {
  int finalA = (pwmDer <= 0) ? 0 : constrain(pwmDer + offsetLadoA, 0, 255);
  int finalB = (pwmIzq <= 0) ? 0 : constrain(pwmIzq + offsetLadoB, 0, 255);

  analogWrite(ENA, finalA);
  analogWrite(ENB, finalB);
}

// Lado A: lado derecho
void moverLadoA(const char* sentido) {
  if (strcmp(sentido, "ADELANTE") == 0) {
    digitalWrite(IN1, HIGH);
    digitalWrite(IN2, LOW);
  } else if (strcmp(sentido, "ATRAS") == 0) {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, HIGH);
  } else {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
  }
}

// Lado B: lado izquierdo (invertido)
void moverLadoB(const char* sentido) {
  if (strcmp(sentido, "ADELANTE") == 0) {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, HIGH);
  } else if (strcmp(sentido, "ATRAS") == 0) {
    digitalWrite(IN3, HIGH);
    digitalWrite(IN4, LOW);
  } else {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, LOW);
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

  ultimaDistS1 = d1;
  ultimaDistS2 = d2;

  long activa = -1;
  if (d1 > 0 && d2 > 0) {
    activa = min(d1, d2);
  } else if (d1 > 0) {
    activa = d1;
  } else if (d2 > 0) {
    activa = d2;
  }

  ultimaDistActiva = activa;
  reportarTelemetria(false);
  return activa;
}

// --- BARRIDO Y GIRO LATERAL AMPLIADO ---
long girarYMedir(bool haciaIzquierda, unsigned long msGiro) {
  if (haciaIzquierda) {
    girarIzquierda();
  } else {
    girarDerecha();
  }
  delay(msGiro);
  detenerMotores();
  delay(PAUSA_ASENTAMIENTO_MS);
  return leerDistanciaPrincipal();
}

TipoObjeto evaluarBarridoLateralAmplio(long distCentro) {
  ultimoEstado = "BARRIDO_LATERAL";
  reportarTelemetria(true);
  logBT("BARRIDO LATERAL AMPLIADO: EXPLORANDO IZQUIERDA Y DERECHA");

  long distIzq = girarYMedir(true, TIEMPO_GIRO_AMPLIO_MS);

  girarYMedir(false, TIEMPO_GIRO_AMPLIO_MS);
  long distDer = girarYMedir(false, TIEMPO_GIRO_AMPLIO_MS);

  girarIzquierda();
  delay(TIEMPO_GIRO_AMPLIO_MS);
  detenerMotores();
  delay(PAUSA_ASENTAMIENTO_MS);

  bool detectaIzq = (distIzq > 0 && distIzq <= UMBRAL_PARED_CM);
  bool detectaDer = (distDer > 0 && distDer <= UMBRAL_PARED_CM);
  bool detectaCen = (distCentro > 0 && distCentro <= UMBRAL_PARED_CM);

  logBT("MEDIDAS BARRIDO -> IZQ: " + String(distIzq) + "cm | CEN: " + String(distCentro) + "cm | DER: " + String(distDer) + "cm");

  if (detectaCen && detectaIzq && detectaDer) {
    logBT("TAMANO: GRANDE (PARED / BLOQUE ANCHO)");
    return OBJETO_PARED;
  }

  if (detectaCen && !(detectaIzq && detectaDer)) {
    logBT("TAMANO: COMPACTO (POSIBLE CANICA)");
    return OBJETO_CANICA;
  }

  if (detectaIzq && !detectaDer) {
    logBT("OBJETO DETECTADO EN SECTOR IZQUIERDO AMPLIO -> REORIENTANDO");
    girarIzquierda();
    delay(TIEMPO_GIRO_AMPLIO_MS / 2);
    detenerMotores();
    return OBJETO_CANICA;
  }

  if (detectaDer && !detectaIzq) {
    logBT("OBJETO DETECTADO EN SECTOR DERECHO AMPLIO -> REORIENTANDO");
    girarDerecha();
    delay(TIEMPO_GIRO_AMPLIO_MS / 2);
    detenerMotores();
    return OBJETO_CANICA;
  }

  logBT("TAMANO: INDEFINIDO / PERDIDO");
  return OBJETO_NINGUNO;
}

void esquivarPared() {
  ultimoEstado = "ESQUIVANDO_PARED";
  reportarTelemetria(true);
  logBT("ACCION: ESQUIVANDO PARED");

  retroceder();
  delay(TIEMPO_ESQUIVE_ATRAS_MS);
  detenerMotores();
  delay(80);

  girarDerecha();
  delay(TIEMPO_ESQUIVE_GIRO_MS);
  detenerMotores();
  delay(80);
}

void buscarCanica() {
  ultimoEstado = "BUSCANDO";
  unsigned long ahora = millis();
  if (!enPulsoBusqueda && (ahora - ultimoPulsoBusqueda >= COOLDOWN_BUSQUEDA_MS)) {
    ultimoPulsoBusqueda = ahora;
    enPulsoBusqueda = true;
    logBT("BUSCANDO CANICA -> GIRO AMPLIO");
    girarIzquierda();
    reportarTelemetria(true);
  } else if (enPulsoBusqueda && (ahora - ultimoPulsoBusqueda >= PULSO_BUSQUEDA_MS)) {
    ultimoPulsoBusqueda = ahora;
    enPulsoBusqueda = false;
    detenerMotores();
  }
}

void aproximarObjetivo() {
  ultimoEstado = "APROXIMANDO";
  reportarTelemetria(true);
  logBT("APROXIMANDO A CANICA");
  avanzar();
  delay(TIEMPO_APROX_MS);
  detenerMotores();
}

// --- BRAZO / PARADA EN X Y CIERRE DE PINZA (PCA9685) ---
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
  moverServo(SERVO_PINZA, PINZA_ABIERTA_GRADOS);
}

bool confirmarDistanciaObjetivo() {
  int confirmaciones = 0;
  for (int i = 0; i < 3; i++) {
    long d = leerDistanciaPrincipal();
    if (d >= DISTANCIA_MIN_PINZA_CM && d <= DISTANCIA_OBJETIVO_CM) {
      confirmaciones++;
    }
    if (i < 2) {
      delay(30);
    }
  }
  return confirmaciones >= 2;
}

void detenerYAgarrarConPinza() {
  detenerMotores();
  delay(80);

  if (!confirmarDistanciaObjetivo()) {
    ultimoEstado = "REINTENTANDO_DIST_X";
    reportarTelemetria(true);
    logBT("PARADA A X CANCELADA: LECTURA FUERA DE RANGO");
    return;
  }

  ultimoEstado = "DETENIDO_CERRANDO_PINZA";
  reportarTelemetria(true);
  logBT("DETENIDO A DISTANCIA X (" + String(ultimaDistActiva) + " CM) -> CERRANDO PINZA");

  moverServo(SERVO_PINZA, PINZA_ABIERTA_GRADOS);
  delay(250);
  moverServo(SERVO_PINZA, PINZA_CERRADA_GRADOS);
  delay(600);

  modoAutonomo = false;
  detenerMotores();
  ultimoEstado = "PINZA_CERRADA_AUTO_OFF";
  reportarTelemetria(true);
  logBT("AGARRE COMPLETO -> MODO_AUTONOMO_OFF");
}

// --- LOGICA PRINCIPAL DE NAVEGACION ---
void ejecutarLogicaNavegacion(long dist) {
  // 1) Si ya esta dentro de la distancia X (y no demasiado pegado), detenerse y cerrar la pinza
  if (dist >= DISTANCIA_MIN_PINZA_CM && dist <= DISTANCIA_OBJETIVO_CM) {
    enPulsoBusqueda = false;
    detenerYAgarrarConPinza();
    return;
  }

  // 2) Si se paso por debajo del minimo de pinza, retroceder un toque para reubicar
  if (dist > 0 && dist < DISTANCIA_MIN_PINZA_CM) {
    enPulsoBusqueda = false;
    detenerMotores();
    ultimoEstado = "MUY_CERCA_RETROCEDIENDO";
    reportarTelemetria(true);
    retroceder();
    delay(150);
    detenerMotores();
    return;
  }

  // 3) Deteccion previa para inspeccionar y aproximar hasta X
  if (dist > 0 && dist <= UMBRAL_DETECCION_CM) {
    enPulsoBusqueda = false;
    detenerMotores();
    ultimoEstado = "OBJETO_DETECTADO";
    reportarTelemetria(true);
    logBT("OBJETO DETECTADO A " + String(dist) + " CM -> FRENANDO");

    TipoObjeto tipo = evaluarBarridoLateralAmplio(dist);

    if (tipo == OBJETO_PARED) {
      esquivarPared();
    } else if (tipo == OBJETO_CANICA) {
      long distActual = leerDistanciaPrincipal();
      if (distActual >= DISTANCIA_MIN_PINZA_CM && distActual <= DISTANCIA_OBJETIVO_CM) {
        detenerYAgarrarConPinza();
      } else {
        aproximarObjetivo();
      }
    } else {
      buscarCanica();
    }
    return;
  }

  // 4) Avance normal mientras no haya deteccion cercana
  enPulsoBusqueda = false;
  ultimoEstado = "AVANZANDO";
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
        ultimoEstado = "MODO_AUTONOMO";
        reportarTelemetria(true);
        logBT("MODO_AUTONOMO_ON");
        break;

      case 'M':
        modoAutonomo = false;
        enPulsoBusqueda = false;
        detenerMotores();
        ultimoEstado = "MODO_MANUAL";
        reportarTelemetria(true);
        logBT("MODO_MANUAL_ON");
        break;

      case 'E':
        detenerMotores();
        evaluarBarridoLateralAmplio(leerDistanciaPrincipal());
        break;

      case 'F': if (!modoAutonomo) { ultimoEstado = "AVANZAR_MAN"; avanzar(); } break;
      case 'B': if (!modoAutonomo) { ultimoEstado = "RETROCEDER_MAN"; retroceder(); } break;
      case 'L': if (!modoAutonomo) { ultimoEstado = "IZQUIERDA_MAN"; girarIzquierda(); } break;
      case 'R': if (!modoAutonomo) { ultimoEstado = "DERECHA_MAN"; girarDerecha(); } break;
      case 'S': detenerMotores(); ultimoEstado = "DETENIDO"; reportarTelemetria(true); break;

      case 'O': moverServo(SERVO_PINZA, PINZA_ABIERTA_GRADOS); break;
      case 'C': moverServo(SERVO_PINZA, PINZA_CERRADA_GRADOS); break;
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

  ultimoEstado = "LISTO";
  reportarTelemetria(true);
  logBT("ORQUITA_CLIENTE_LISTO");
}

void loop() {
  leerBluetooth();

  if (modoAutonomo) {
    long dist = leerDistanciaPrincipal();
    ejecutarLogicaNavegacion(dist);
  } else {
    reportarTelemetria(false);
  }

  delay(40);
}