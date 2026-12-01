#include <SoftwareSerial.h>
#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

// --- 1. COMUNICACION BLUETOOTH (HC-06 en pines 10 y 11) ---
const int PIN_BT_RX = 10;
const int PIN_BT_TX = 11;
SoftwareSerial bluetooth(PIN_BT_RX, PIN_BT_TX);

// --- 2. SERVOMOTORES (PCA9685 por I2C en A4/A5) ---
Adafruit_PWMServoDriver pca = Adafruit_PWMServoDriver(0x40);
const int PIN_PCA_OE = 2;
#define SERVOMIN 150
#define SERVOMAX 600

const int SERVO_BASE      = 0;
const int SERVO_ESLABON_1 = 1;
const int SERVO_ESLABON_2 = 3;
const int SERVO_ESLABON_3 = 4;
const int SERVO_QUINTO    = 12;

const int BASE_REPOSO       = 90;
const int ESLABON1_REPOSO   = 120;
const int ESLABON2_REPOSO   = 120;
const int ESLABON3_REPOSO   = 130;
const int GARRA_ABIERTA     = 170;
const int GARRA_CERRADA     = 140;

// Postura para bajar y atrapar: Eslabon 1 a 90, Eslabon 2 y 3 en su postura
const int ESLABON1_ATRAPAR  = 90;
const int ESLABON2_ATRAPAR  = 78;
const int ESLABON3_ATRAPAR  = 105;

// Postura para llevar y soltar sobre el Sensor 2
const int BASE_SOLTAR_S2     = 90;
const int ESLABON1_SOLTAR_S2 = 100;
const int ESLABON2_SOLTAR_S2 = 95;
const int ESLABON3_SOLTAR_S2 = 85;

// --- 3. MOTORES DC (Driver L298N) ---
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

// --- 5. PARAMETROS DE MOVIMIENTO FORZADO Y DETECCION ---
const int UMBRAL_DETECCION_CM     = 30;
const int UMBRAL_FRENTE_LIBRE_CM  = 34;
const int DISTANCIA_OBJETIVO_CM   = 15;
const int DISTANCIA_MIN_PINZA_CM  = 2;
const int MAX_ROTACIONES_BUSQUEDA = 10;

const int UMBRAL_CAIDA_S2_CM          = 24;
const unsigned long VENTANA_CAIDA_S2_MS = 2000;

const int VEL_AVANCE_BASE  = 190;
const int VEL_GIRO_BASE    = 180;
const int VEL_GIRO_FORZADO = 230;
int offsetLadoA = 0;
int offsetLadoB = 0;

const unsigned long TIEMPO_TRAMO_AVANCE_MS   = 380;
const unsigned long TIEMPO_GIRO_ALREDEDOR_MS = 240;
const unsigned long TIEMPO_ROTACION_BUSCA_MS = 200;
const unsigned long PAUSA_ASENTAMIENTO_MS    = 100;
const unsigned long TIEMPO_ESQUIVE_ATRAS_MS  = 300;
const unsigned long TIEMPO_GIRO_FORZADO_MS   = 1200;
const unsigned long TIEMPO_PASO_FORZADO_MS   = 320;
const unsigned long TIEMPO_APROX_MS          = 190;
const unsigned long INTERVALO_TELEMETRIA_MS  = 250;

bool modoAutonomo = false;
bool decisionExternaJava = true;
unsigned long ultimaTelemetria = 0;

long ultimaDistS1 = -1;
long ultimaDistS2 = -1;
long ultimaDistActiva = -1;
String ultimoEstado = "INICIO";
String sensorActivoNombre = "S1";
int contadorCapturasSeguras = 0;
int anguloActualServo[16];
String bufferSerialJava = "";

void leerComandos();
void ejecutarCapturaForzada();
void esquivarParedForzadoDerecha();
void aproximarForzado();
void rotarBuscandoCanicaForzado();

void emitirLinea(const String &msg) {
  Serial.println(msg);
  bluetooth.println(msg);
}

void reportarEvento(const String &categoria, const String &detalle) {
  emitirLinea("EVENTO;" + categoria + ";" + detalle);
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
  linea += ";SENSOR:" + sensorActivoNombre;
  linea += ";CAPTURAS:" + String(contadorCapturasSeguras);
  linea += ";ESTADO:" + ultimoEstado;
  emitirLinea(linea);
}

void esperarAtendiendoComandos(unsigned long ms) {
  unsigned long inicio = millis();
  while (millis() - inicio < ms) {
    leerComandos();
    reportarTelemetria(false);
    delay(5);
  }
}

void forzarMotores(int dirDer, int dirIzq, int pwmDer, int pwmIzq) {
  if (dirDer > 0) {
    digitalWrite(IN1, HIGH);
    digitalWrite(IN2, LOW);
  } else if (dirDer < 0) {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, HIGH);
  } else {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
  }

  if (dirIzq > 0) {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, HIGH);
  } else if (dirIzq < 0) {
    digitalWrite(IN3, HIGH);
    digitalWrite(IN4, LOW);
  } else {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, LOW);
  }

  int valA = (dirDer == 0 || pwmDer <= 0) ? 0 : constrain(pwmDer + offsetLadoA, 145, 255);
  int valB = (dirIzq == 0 || pwmIzq <= 0) ? 0 : constrain(pwmIzq + offsetLadoB, 145, 255);

  analogWrite(ENA, valA);
  analogWrite(ENB, valB);
}

void detenerMotores() {
  forzarMotores(0, 0, 0, 0);
}

void avanzarRecto() {
  forzarMotores(1, 1, VEL_AVANCE_BASE, VEL_AVANCE_BASE);
}

void retrocederRecto() {
  forzarMotores(-1, -1, VEL_AVANCE_BASE, VEL_AVANCE_BASE);
}

void girarIzquierda() {
  forzarMotores(1, -1, VEL_GIRO_BASE, VEL_GIRO_BASE);
}

void girarDerecha() {
  forzarMotores(-1, 1, VEL_GIRO_BASE, VEL_GIRO_BASE);
}

void forzarGiroDerechaEsquive(unsigned long duracionMs) {
  forzarMotores(-1, 1, VEL_GIRO_FORZADO, VEL_GIRO_FORZADO);
  esperarAtendiendoComandos(duracionMs);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);
}

void escribirServoForzado(int canal, int grados) {
  if (canal < 0 || canal > 15) return;
  grados = constrain(grados, 0, 180);
  anguloActualServo[canal] = grados;
  int pulso = map(grados, 0, 180, SERVOMIN, SERVOMAX);
  pca.setPWM(canal, 0, pulso);
}

void moverServoSuave(int canal, int destino, int paso = 3, int demoraMs = 14) {
  if (canal < 0 || canal > 15) return;
  destino = constrain(destino, 0, 180);
  int actual = anguloActualServo[canal];

  if (actual < destino) {
    for (int g = actual; g <= destino; g += paso) {
      escribirServoForzado(canal, g);
      delay(demoraMs);
    }
  } else {
    for (int g = actual; g >= destino; g -= paso) {
      escribirServoForzado(canal, g);
      delay(demoraMs);
    }
  }
  escribirServoForzado(canal, destino);
}

void moverServoLentoCaptura(int canal, int destino) {
  moverServoSuave(canal, destino, 2, 22);
}

void posicionReposoBrazo() {
  moverServoSuave(SERVO_BASE, BASE_REPOSO);
  moverServoSuave(SERVO_ESLABON_1, ESLABON1_REPOSO);
  moverServoSuave(SERVO_ESLABON_2, ESLABON2_REPOSO);
  moverServoSuave(SERVO_ESLABON_3, ESLABON3_REPOSO);
  moverServoSuave(SERVO_QUINTO, GARRA_ABIERTA);
}

long obtenerDistancia(int pinTrig, int pinEcho) {
  long muestras[3];
  int n = 0;

  for (int i = 0; i < 3; i++) {
    digitalWrite(pinTrig, LOW);
    delayMicroseconds(2);
    digitalWrite(pinTrig, HIGH);
    delayMicroseconds(10);
    digitalWrite(pinTrig, LOW);

    long duracion = pulseIn(pinEcho, HIGH, 20000);
    if (duracion > 0) {
      long cm = duracion / 58;
      if (cm >= 2 && cm <= 120) {
        muestras[n++] = cm;
      }
    }
    if (i < 2) delay(6);
  }

  if (n == 0) return -1;
  if (n == 1) return muestras[0];

  for (int i = 0; i < n - 1; i++) {
    for (int j = i + 1; j < n; j++) {
      if (muestras[j] < muestras[i]) {
        long aux = muestras[i];
        muestras[i] = muestras[j];
        muestras[j] = aux;
      }
    }
  }
  return muestras[n / 2];
}

long leerSensor1Navegacion() {
  long d1 = obtenerDistancia(TRIG_SENSOR_1, ECHO_SENSOR_1);
  ultimaDistS1 = d1;
  ultimaDistActiva = d1;
  sensorActivoNombre = (d1 > 0) ? "S1" : "NINGUNO";
  reportarTelemetria(false);
  return d1;
}

bool detectarCaidaEnSensor2(long &distCaida) {
  unsigned long inicio = millis();
  long lineaBase = obtenerDistancia(TRIG_SENSOR_2, ECHO_SENSOR_2);

  while (millis() - inicio < VENTANA_CAIDA_S2_MS) {
    leerComandos();
    long d2 = obtenerDistancia(TRIG_SENSOR_2, ECHO_SENSOR_2);
    ultimaDistS2 = d2;

    if (d2 > 0 && d2 <= UMBRAL_CAIDA_S2_CM) {
      if (lineaBase <= 0 || abs(lineaBase - d2) >= 2 || d2 <= UMBRAL_CAIDA_S2_CM) {
        distCaida = d2;
        return true;
      }
    }
    delay(15);
  }
  return false;
}

long girarYMedirS1(bool haciaIzquierda, unsigned long msGiro) {
  if (haciaIzquierda) {
    girarIzquierda();
  } else {
    girarDerecha();
  }
  esperarAtendiendoComandos(msGiro);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);
  return leerSensor1Navegacion();
}

bool verificarAlrededorYReportar(long &distDetectada) {
  ultimoEstado = "VERIFICANDO_ALREDEDOR";
  reportarTelemetria(true);

  long distCen = leerSensor1Navegacion();
  long distIzq = girarYMedirS1(true, TIEMPO_GIRO_ALREDEDOR_MS);
  girarDerecha();
  esperarAtendiendoComandos(TIEMPO_GIRO_ALREDEDOR_MS);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);

  long distDer = girarYMedirS1(false, TIEMPO_GIRO_ALREDEDOR_MS);
  girarIzquierda();
  esperarAtendiendoComandos(TIEMPO_GIRO_ALREDEDOR_MS);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);

  emitirLinea("ANALISIS;IZQ:" + String(distIzq) + ";CEN:" + String(distCen) + ";DER:" + String(distDer));

  bool hayCen = (distCen > 0 && distCen <= UMBRAL_DETECCION_CM);
  bool hayIzq = (distIzq > 0 && distIzq <= UMBRAL_DETECCION_CM);
  bool hayDer = (distDer > 0 && distDer <= UMBRAL_DETECCION_CM);

  if (!hayCen && !hayIzq && !hayDer) {
    distDetectada = -1;
    return false;
  }

  if (hayCen) distDetectada = distCen;
  else if (hayIzq) distDetectada = distIzq;
  else distDetectada = distDer;

  return true;
}

void rotarBuscandoCanicaForzado() {
  ultimoEstado = "ROTANDO_BUSCANDO_CANICA";
  reportarTelemetria(true);

  for (int i = 0; i < MAX_ROTACIONES_BUSQUEDA && modoAutonomo; i++) {
    forzarMotores(-1, 1, VEL_GIRO_FORZADO, VEL_GIRO_FORZADO);
    esperarAtendiendoComandos(TIEMPO_ROTACION_BUSCA_MS);
    detenerMotores();
    esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);

    long d = leerSensor1Navegacion();
    if (d > 0 && d <= UMBRAL_DETECCION_CM) {
      ultimoEstado = "OBJETIVO_EN_MIRA";
      reportarTelemetria(true);
      return;
    }
  }
}

void esquivarParedForzadoDerecha() {
  ultimoEstado = "ESQUIVANDO_FORZADO_DER";
  reportarTelemetria(true);
  reportarEvento("NAVEGACION", "ESQUIVE_FORZADO_DERECHA");

  posicionReposoBrazo();

  forzarMotores(-1, -1, VEL_AVANCE_BASE, VEL_AVANCE_BASE);
  esperarAtendiendoComandos(TIEMPO_ESQUIVE_ATRAS_MS);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);

  forzarGiroDerechaEsquive(TIEMPO_GIRO_FORZADO_MS);

  for (int i = 0; i < 3; i++) {
    long distFrente = leerSensor1Navegacion();
    if (distFrente <= 0 || distFrente > UMBRAL_FRENTE_LIBRE_CM) {
      break;
    }
    forzarGiroDerechaEsquive(TIEMPO_PASO_FORZADO_MS);
  }

  ultimoEstado = "ESQUIVE_DERECHA_OK";
  reportarTelemetria(true);
}

void aproximarForzado() {
  ultimoEstado = "APROXIMANDO_FORZADO";
  reportarTelemetria(true);
  forzarMotores(1, 1, VEL_AVANCE_BASE, VEL_AVANCE_BASE);
  esperarAtendiendoComandos(TIEMPO_APROX_MS);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);
}

void ejecutarCapturaForzada() {
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);

  long distS1Ref = leerSensor1Navegacion();
  ultimoEstado = "BAJANDO_LENTO_CAPTURA";
  reportarTelemetria(true);
  reportarEvento("CAPTURA", "BAJANDO_LENTO_S1:" + String(distS1Ref));

  moverServoLentoCaptura(SERVO_QUINTO, GARRA_ABIERTA);
  moverServoLentoCaptura(SERVO_ESLABON_1, ESLABON1_ATRAPAR);
  moverServoLentoCaptura(SERVO_ESLABON_2, ESLABON2_ATRAPAR);
  moverServoLentoCaptura(SERVO_ESLABON_3, ESLABON3_ATRAPAR);
  delay(220);

  ultimoEstado = "CERRANDO_GARRA";
  reportarTelemetria(true);
  moverServoLentoCaptura(SERVO_QUINTO, GARRA_CERRADA);
  delay(450);

  ultimoEstado = "SOLTANDO_SOBRE_SENSOR2";
  reportarTelemetria(true);
  reportarEvento("CAPTURA", "LLEVANDO_A_SENSOR2");

  moverServoSuave(SERVO_BASE, BASE_SOLTAR_S2);
  moverServoSuave(SERVO_ESLABON_1, ESLABON1_SOLTAR_S2);
  moverServoSuave(SERVO_ESLABON_2, ESLABON2_SOLTAR_S2);
  moverServoSuave(SERVO_ESLABON_3, ESLABON3_SOLTAR_S2);
  delay(220);
  moverServoSuave(SERVO_QUINTO, GARRA_ABIERTA);

  long distCaidaS2 = -1;
  bool cayo = detectarCaidaEnSensor2(distCaidaS2);

  posicionReposoBrazo();

  if (cayo) {
    contadorCapturasSeguras++;
    ultimoEstado = "CAIDA_REGISTRADA_S2";
    reportarTelemetria(true);
    emitirLinea("REGISTRO;DIST_S1:" + String(distS1Ref) +
                ";CAIDA_S2:" + String(distCaidaS2) +
                ";CAPTURAS:" + String(contadorCapturasSeguras));
  } else {
    ultimoEstado = "SIN_CAIDA_EN_SENSOR2";
    reportarTelemetria(true);
  }
}

void ejecutarLogicaNavegacion(long distS1) {
  if (distS1 >= DISTANCIA_MIN_PINZA_CM && distS1 <= DISTANCIA_OBJETIVO_CM) {
    detenerMotores();
    ultimoEstado = "ELEMENTO_DETECTADO_PROX";
    reportarTelemetria(true);
    long dTmp = distS1;
    verificarAlrededorYReportar(dTmp);
    if (!decisionExternaJava) {
      esquivarParedForzadoDerecha();
    }
    return;
  }

  ultimoEstado = "AVANZANDO_TRAMO";
  forzarMotores(1, 1, VEL_AVANCE_BASE, VEL_AVANCE_BASE);
  esperarAtendiendoComandos(TIEMPO_TRAMO_AVANCE_MS);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);

  long distAlrededor = -1;
  bool detecto = verificarAlrededorYReportar(distAlrededor);

  if (detecto && distAlrededor > 0 && distAlrededor <= UMBRAL_DETECCION_CM) {
    ultimoEstado = "ELEMENTO_DETECTADO_S1";
    reportarTelemetria(true);
    if (!decisionExternaJava) {
      rotarBuscandoCanicaForzado();
    }
    return;
  }

  ultimoEstado = "SIGUIENDO_AVANCE";
  reportarTelemetria(true);
}

void procesarLineaSerialJava(String linea) {
  linea.trim();
  linea.toUpperCase();
  if (linea.length() == 0) return;

  if (linea == "CMD:CAPTURAR_CANICA") {
    ejecutarCapturaForzada();
  } else if (linea == "CMD:ESQUIVAR_PARED") {
    esquivarParedForzadoDerecha();
  } else if (linea == "CMD:APROXIMAR") {
    aproximarForzado();
  } else if (linea == "CMD:BUSCAR") {
    rotarBuscandoCanicaForzado();
  } else if (linea == "CMD:JAVA_AUTONOMO_ON") {
    decisionExternaJava = true;
    modoAutonomo = true;
    ultimoEstado = "MODO_AUTONOMO";
    reportarTelemetria(true);
    emitirLinea("JAVA_AUTONOMO_ON");
  } else if (linea == "CMD:JAVA_AUTONOMO_OFF") {
    decisionExternaJava = false;
    modoAutonomo = false;
    detenerMotores();
    ultimoEstado = "MODO_MANUAL";
    reportarTelemetria(true);
    emitirLinea("JAVA_AUTONOMO_OFF");
  }
}

void procesarCaracter(char comando) {
  comando = toupper(comando);

  switch (comando) {
    case 'A':
      modoAutonomo = true;
      ultimoEstado = "MODO_AUTONOMO";
      reportarTelemetria(true);
      emitirLinea("MODO_AUTONOMO_ON");
      break;

    case 'M':
      modoAutonomo = false;
      detenerMotores();
      posicionReposoBrazo();
      ultimoEstado = "MODO_MANUAL";
      reportarTelemetria(true);
      emitirLinea("MODO_MANUAL_ON");
      break;

    case 'W': {
      long dRef = -1;
      detenerMotores();
      verificarAlrededorYReportar(dRef);
      break;
    }

    case 'T': {
      long dCaida = -1;
      bool ok = detectarCaidaEnSensor2(dCaida);
      emitirLinea(ok ? ("PRUEBA_S2_CAIDA:" + String(dCaida)) : "PRUEBA_S2_SIN_CAIDA");
      break;
    }

    case 'F': if (!modoAutonomo) { ultimoEstado = "AVANZAR_MAN"; avanzarRecto(); reportarTelemetria(true); } break;
    case 'B': if (!modoAutonomo) { ultimoEstado = "RETROCEDER_MAN"; retrocederRecto(); reportarTelemetria(true); } break;
    case 'L': if (!modoAutonomo) { ultimoEstado = "IZQUIERDA_MAN"; girarIzquierda(); reportarTelemetria(true); } break;
    case 'R': if (!modoAutonomo) { ultimoEstado = "DERECHA_MAN"; girarDerecha(); reportarTelemetria(true); } break;
    case 'S': detenerMotores(); ultimoEstado = "DETENIDO"; reportarTelemetria(true); break;

    case 'O': moverServoSuave(SERVO_QUINTO, GARRA_ABIERTA); break;
    case 'C': moverServoSuave(SERVO_QUINTO, GARRA_CERRADA); break;
    default: break;
  }
}

void leerComandos() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();

    if (c == '\n' || c == '\r') {
      if (bufferSerialJava.length() > 0) {
        String lineaCompleta = bufferSerialJava;
        bufferSerialJava = "";
        lineaCompleta.trim();
        String upper = lineaCompleta;
        upper.toUpperCase();

        if (upper.startsWith("CMD:")) {
          procesarLineaSerialJava(lineaCompleta);
        } else if (lineaCompleta.length() == 1) {
          procesarCaracter(lineaCompleta.charAt(0));
        }
      }
    } else {
      bufferSerialJava += c;
    }
  }

  while (bluetooth.available() > 0) {
    char c = (char)bluetooth.read();
    if (c == '\n' || c == '\r') {
      if (bufferSerialJava.length() > 0) {
        String lineaCompleta = bufferSerialJava;
        bufferSerialJava = "";
        lineaCompleta.trim();
        String upper = lineaCompleta;
        upper.toUpperCase();

        if (upper.startsWith("CMD:")) {
          procesarLineaSerialJava(lineaCompleta);
        } else if (lineaCompleta.length() == 1) {
          procesarCaracter(lineaCompleta.charAt(0));
        }
      }
    } else {
      bufferSerialJava += c;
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

  Serial.begin(9600);
  bluetooth.begin(9600);

  for (int i = 0; i < 16; i++) {
    anguloActualServo[i] = 90;
  }

  pca.begin();
  pca.setPWMFreq(50);

  posicionReposoBrazo();
  detenerMotores();

  ultimoEstado = "LISTO";
  reportarTelemetria(true);
  emitirLinea("ORQUITA_LISTO_COMPLETO");
}

void loop() {
  leerComandos();

  if (modoAutonomo) {
    long dist = leerSensor1Navegacion();
    ejecutarLogicaNavegacion(dist);
  } else {
    reportarTelemetria(false);
  }

  delay(35);
}