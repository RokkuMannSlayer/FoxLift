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

// Canales verificados en la PCA9685
const int SERVO_BASE      = 0;
const int SERVO_ESLABON_1 = 1;
const int SERVO_ESLABON_2 = 3;
const int SERVO_ESLABON_3 = 4;
const int SERVO_QUINTO    = 12; // Garra / pinza

// Angulos de brazo y garra (ajustables segun mecanica)
const int BASE_REPOSO       = 90;
const int ESLABON1_REPOSO   = 120;
const int ESLABON2_REPOSO   = 120;
const int ESLABON3_REPOSO   = 130;
const int GARRA_ABIERTA     = 170;
const int GARRA_CERRADA     = 140;

// Postura para atrapar al frente (eslabon 1 a 90, eslabon 2 y 3 en su postura)
const int ESLABON1_ATRAPAR  = 90;
const int ESLABON2_ATRAPAR  = 78;
const int ESLABON3_ATRAPAR  = 105;

// Postura para llevar y soltar sobre el Sensor 2
const int BASE_SOLTAR_S2     = 90;
const int ESLABON1_SOLTAR_S2 = 100;
const int ESLABON2_SOLTAR_S2 = 95;
const int ESLABON3_SOLTAR_S2 = 85;

// --- 3. MOTORES DC (Driver L298N) ---
// OUT1/OUT2 (IN1/IN2, ENA): lado derecho | OUT3/OUT4 (IN3/IN4, ENB): lado izquierdo
const int ENA = 3;
const int IN1 = 5;
const int IN2 = 6;

const int ENB = 9;
const int IN3 = A0;
const int IN4 = A1;

// --- 4. SENSORES DE ULTRASONIDO ---
// Sensor 1: navegacion, deteccion y esquive de pared/obstaculos
const int TRIG_SENSOR_1 = 7;
const int ECHO_SENSOR_1 = 8;

// Sensor 2: EXCLUSIVO para detectar la caida de la canica al soltarla
const int TRIG_SENSOR_2 = 12;
const int ECHO_SENSOR_2 = 13;

// --- 5. PARAMETROS DE NAVEGACION, ESQUIVE DERECHA Y CAIDA EN SENSOR 2 ---
const int UMBRAL_DETECCION_CM     = 28;
const int UMBRAL_FRENTE_LIBRE_CM  = 36;
const int DISTANCIA_OBJETIVO_CM   = 14;
const int DISTANCIA_MIN_PINZA_CM  = 3;
const int UMBRAL_PARED_CM         = 34;
const int TOLERANCIA_ESTABLE_CM   = 4;
const int MAX_PASOS_ESQUIVE_EXTRA = 14;

// Umbral de caida sobre Sensor 2 (cm): lectura corta al pasar la canica cayendo
const int UMBRAL_CAIDA_S2_CM          = 22;
const unsigned long VENTANA_CAIDA_S2_MS = 1800;

// Velocidad intermedia controlada para avanzar y girar con mejor deteccion
const int VEL_AVANCE_BASE  = 185;
const int VEL_GIRO_BASE    = 175;
const int VEL_GIRO_FORZADO = 225;
int offsetLadoA = 0; // Ajuste fino PWM lado derecho (OUT1/OUT2)
int offsetLadoB = 0; // Ajuste fino PWM lado izquierdo (OUT3/OUT4)

const unsigned long TIEMPO_GIRO_BARRIDO_MS  = 320;
const unsigned long PAUSA_ASENTAMIENTO_MS   = 110;
const unsigned long TIEMPO_ESQUIVE_ATRAS_MS = 320;
const unsigned long TIEMPO_GIRO_FORZADO_MS  = 1250;
const unsigned long TIEMPO_PASO_FORZADO_MS  = 320;
const unsigned long TIEMPO_APROX_MS         = 180;
const unsigned long COOLDOWN_BUSQUEDA_MS    = 90;
const unsigned long PULSO_BUSQUEDA_MS       = 220;
const unsigned long INTERVALO_TELEMETRIA_MS = 300;

enum TipoObjeto {
  OBJETO_NINGUNO,
  OBJETO_CANICA,
  OBJETO_PARED
};

bool modoAutonomo = false;
bool decisionExternaJava = true;
unsigned long ultimoPulsoBusqueda = 0;
bool enPulsoBusqueda = false;
unsigned long ultimaTelemetria = 0;

long ultimaDistS1 = -1;
long ultimaDistS2 = -1;
long ultimaDistActiva = -1;
String ultimoEstado = "INICIO";
String sensorActivoNombre = "S1";
int contadorCapturasSeguras = 0;
int anguloActualServo[16];
String bufferSerialJava = "";
String bufferBluetooth = "";

void leerComandos();
void ejecutarCapturaYRegistroEnSensor2(bool forzarSinValidarDistancia = false);
void esquivarParedMuchoDerecha();
void aproximarObjetivo();
void buscarConMovimiento();

void logMsg(const String &msg) {
  Serial.println(msg);
  bluetooth.println(msg);
}

void reportarEvento(const String &categoria, const String &detalle) {
  logMsg("EVENTO;" + categoria + ";" + detalle);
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
  logMsg(linea);
}

void esperarAtendiendoComandos(unsigned long ms) {
  unsigned long inicio = millis();
  while (millis() - inicio < ms) {
    leerComandos();
    delay(5);
  }
}

void aplicarVelocidad(int pwmDer, int pwmIzq) {
  int valA = (pwmDer <= 0) ? 0 : constrain(pwmDer + offsetLadoA, 135, 255);
  int valB = (pwmIzq <= 0) ? 0 : constrain(pwmIzq + offsetLadoB, 135, 255);

  analogWrite(ENA, valA);
  analogWrite(ENB, valB);
}

// Lado A (OUT1 / OUT2): lado derecho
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

// Lado B (OUT3 / OUT4): lado izquierdo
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
  analogWrite(ENA, 0);
  analogWrite(ENB, 0);
}

void avanzarRecto() {
  moverLadoA("ADELANTE");
  moverLadoB("ADELANTE");
  aplicarVelocidad(VEL_AVANCE_BASE, VEL_AVANCE_BASE);
}

void retrocederRecto() {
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

void forzarGiroDerechaEsquive(unsigned long duracionMs) {
  moverLadoA("ATRAS");
  moverLadoB("ADELANTE");

  int pwmDer = constrain(VEL_GIRO_FORZADO + offsetLadoA, 175, 255);
  int pwmIzq = constrain(VEL_GIRO_FORZADO + offsetLadoB, 175, 255);

  analogWrite(ENA, pwmDer);
  analogWrite(ENB, pwmIzq);

  esperarAtendiendoComandos(duracionMs);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);
}

// --- BRAZO / SERVOMOTORES (PCA9685) ---
void escribirServo(int canal, int grados) {
  if (canal < 0 || canal > 15) return;
  grados = constrain(grados, 0, 180);
  anguloActualServo[canal] = grados;
  int pulso = map(grados, 0, 180, SERVOMIN, SERVOMAX);
  pca.setPWM(canal, 0, pulso);
}

void moverServoSuave(int canal, int destino, int paso = 3, int demoraMs = 15) {
  if (canal < 0 || canal > 15) return;
  destino = constrain(destino, 0, 180);
  int actual = anguloActualServo[canal];

  if (actual < destino) {
    for (int g = actual; g <= destino; g += paso) {
      escribirServo(canal, g);
      delay(demoraMs);
    }
  } else {
    for (int g = actual; g >= destino; g -= paso) {
      escribirServo(canal, g);
      delay(demoraMs);
    }
  }
  escribirServo(canal, destino);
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

// --- LECTURA DE ULTRASONIDOS ---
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

// --- BARRIDO CON SENSOR 1 Y CLASIFICACION ---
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

TipoObjeto clasificarElementoEnFrente(long distCentro) {
  ultimoEstado = "ANALIZANDO_ELEMENTO";
  reportarTelemetria(true);

  long distIzq = girarYMedirS1(true, TIEMPO_GIRO_BARRIDO_MS);
  girarDerecha();
  esperarAtendiendoComandos(TIEMPO_GIRO_BARRIDO_MS);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);

  long distDer = girarYMedirS1(false, TIEMPO_GIRO_BARRIDO_MS);
  girarIzquierda();
  esperarAtendiendoComandos(TIEMPO_GIRO_BARRIDO_MS);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);

  logMsg("ANALISIS;IZQ:" + String(distIzq) + ";CEN:" + String(distCentro) + ";DER:" + String(distDer));

  bool hayIzq = (distIzq > 0 && distIzq <= UMBRAL_PARED_CM);
  bool hayDer = (distDer > 0 && distDer <= UMBRAL_PARED_CM);
  bool hayCen = (distCentro > 0 && distCentro <= UMBRAL_PARED_CM);

  bool superficieAmpliaConstante = hayCen && hayIzq && hayDer &&
                                    (abs(distIzq - distCentro) <= 8) &&
                                    (abs(distDer - distCentro) <= 8);

  if (superficieAmpliaConstante || (hayCen && hayIzq && hayDer)) {
    ultimoEstado = "DETECTADO_PARED";
    reportarEvento("CLASIFICACION", "PARED");
    return OBJETO_PARED;
  }

  if (hayCen && !hayIzq && !hayDer) {
    ultimoEstado = "DETECTADO_OBJETO_CENTRO";
    reportarEvento("CLASIFICACION", "OBJETO_PUNTUAL");
    return OBJETO_CANICA;
  }

  if (hayIzq && !hayDer) {
    ultimoEstado = "OBJETO_A_LA_IZQUIERDA";
    reportarEvento("CLASIFICACION", "OBJETO_IZQ");
    if (!decisionExternaJava) {
      girarIzquierda();
      esperarAtendiendoComandos(TIEMPO_GIRO_BARRIDO_MS / 2);
      detenerMotores();
      esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);
    }
    return OBJETO_CANICA;
  }

  if (hayDer && !hayIzq) {
    ultimoEstado = "OBJETO_A_LA_DERECHA";
    reportarEvento("CLASIFICACION", "OBJETO_DER");
    if (!decisionExternaJava) {
      girarDerecha();
      esperarAtendiendoComandos(TIEMPO_GIRO_BARRIDO_MS / 2);
      detenerMotores();
      esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);
    }
    return OBJETO_CANICA;
  }

  ultimoEstado = "SIN_OBJETIVO";
  reportarEvento("CLASIFICACION", "NINGUNO");
  return OBJETO_NINGUNO;
}

// --- ESQUIVE CON GIRO LARGO Y FORZADO A LA DERECHA ---
void esquivarParedMuchoDerecha() {
  ultimoEstado = "FORZANDO_GIRO_DERECHA";
  reportarTelemetria(true);
  reportarEvento("NAVEGACION", "FORZAR_GIRO_DERECHA");

  posicionReposoBrazo();

  retrocederRecto();
  esperarAtendiendoComandos(TIEMPO_ESQUIVE_ATRAS_MS);
  detenerMotores();
  esperarAtendiendoComandos(80);

  forzarGiroDerechaEsquive(TIEMPO_GIRO_FORZADO_MS);

  int pasosExtra = 0;
  while (pasosExtra < MAX_PASOS_ESQUIVE_EXTRA) {
    long distFrente = leerSensor1Navegacion();
    if (distFrente <= 0 || distFrente > UMBRAL_FRENTE_LIBRE_CM) {
      ultimoEstado = "ESQUIVE_DERECHA_OK";
      reportarTelemetria(true);
      reportarEvento("NAVEGACION", "FRENTE_LIBRE_DERECHA:" + String(pasosExtra));
      return;
    }

    forzarGiroDerechaEsquive(TIEMPO_PASO_FORZADO_MS);
    pasosExtra++;
  }

  ultimoEstado = "ESQUIVE_DERECHA_FIN";
  reportarTelemetria(true);
  reportarEvento("NAVEGACION", "FIN_GIRO_DERECHA:" + String(pasosExtra));
}

void buscarConMovimiento() {
  ultimoEstado = "BUSCANDO_MOVIMIENTO";
  unsigned long ahora = millis();
  if (!enPulsoBusqueda && (ahora - ultimoPulsoBusqueda >= COOLDOWN_BUSQUEDA_MS)) {
    ultimoPulsoBusqueda = ahora;
    enPulsoBusqueda = true;
    girarDerecha();
    reportarTelemetria(true);
  } else if (enPulsoBusqueda && (ahora - ultimoPulsoBusqueda >= PULSO_BUSQUEDA_MS)) {
    ultimoPulsoBusqueda = ahora;
    enPulsoBusqueda = false;
    avanzarRecto();
    esperarAtendiendoComandos(160);
    detenerMotores();
  }
}

void aproximarObjetivo() {
  ultimoEstado = "APROXIMANDO_OBJETO";
  reportarTelemetria(true);
  avanzarRecto();
  esperarAtendiendoComandos(TIEMPO_APROX_MS);
  detenerMotores();
}

// --- CAPTURA CON BRAZO + SOLTAR SOBRE SENSOR 2 Y REGISTRAR CAIDA ---
bool confirmarDistanciaEnS1(long &distanciaConfirmada) {
  long lecturas[3];
  int validas = 0;

  for (int i = 0; i < 3; i++) {
    long d = leerSensor1Navegacion();
    if (d >= DISTANCIA_MIN_PINZA_CM && d <= DISTANCIA_OBJETIVO_CM) {
      lecturas[validas++] = d;
    }
    if (i < 2) {
      esperarAtendiendoComandos(25);
    }
  }

  if (validas < 1) {
    return false;
  }

  long minV = lecturas[0];
  long maxV = lecturas[0];
  long suma = 0;
  for (int i = 0; i < validas; i++) {
    if (lecturas[i] < minV) minV = lecturas[i];
    if (lecturas[i] > maxV) maxV = lecturas[i];
    suma += lecturas[i];
  }

  if ((maxV - minV) > TOLERANCIA_ESTABLE_CM) {
    return false;
  }

  distanciaConfirmada = suma / validas;
  return true;
}

void ejecutarCapturaYRegistroEnSensor2(bool forzarSinValidarDistancia) {
  detenerMotores();
  esperarAtendiendoComandos(70);

  long distS1Confirmada = ultimaDistS1;
  if (!forzarSinValidarDistancia && !confirmarDistanciaEnS1(distS1Confirmada)) {
    ultimoEstado = "CAPTURA_NO_CONFIRMADA";
    reportarTelemetria(true);
    reportarEvento("CAPTURA", "CANCELADA_DIST_S1");
    return;
  }

  ultimoEstado = "ATRAPANDO_CANICA";
  reportarTelemetria(true);
  reportarEvento("CAPTURA", "ATRAPAR_DIST_S1:" + String(distS1Confirmada));

  // Bajar lento: Eslabon 1 a 90, Eslabon 2 y 3 en su postura, luego solo cerrar la garra
  moverServoLentoCaptura(SERVO_QUINTO, GARRA_ABIERTA);
  moverServoLentoCaptura(SERVO_ESLABON_1, ESLABON1_ATRAPAR);
  moverServoLentoCaptura(SERVO_ESLABON_2, ESLABON2_ATRAPAR);
  moverServoLentoCaptura(SERVO_ESLABON_3, ESLABON3_ATRAPAR);
  delay(220);
  moverServoLentoCaptura(SERVO_QUINTO, GARRA_CERRADA);
  delay(400);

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
    logMsg("REGISTRO;DIST_S1:" + String(distS1Confirmada) +
           ";CAIDA_S2:" + String(distCaidaS2) +
           ";CAPTURAS:" + String(contadorCapturasSeguras));
  } else {
    ultimoEstado = "SIN_CAIDA_EN_SENSOR2";
    reportarTelemetria(true);
    reportarEvento("CAPTURA", "NO_DETECTADA_CAIDA_S2");
  }
}

// --- LOGICA PRINCIPAL DE NAVEGACION CON SENSOR 1 ---
void ejecutarLogicaNavegacion(long distS1) {
  if (distS1 >= DISTANCIA_MIN_PINZA_CM && distS1 <= DISTANCIA_OBJETIVO_CM) {
    enPulsoBusqueda = false;
    detenerMotores();
    ultimoEstado = "ELEMENTO_DETECTADO_CAPTURA";
    reportarTelemetria(true);
    if (!decisionExternaJava) {
      ejecutarCapturaYRegistroEnSensor2(false);
    }
    return;
  }

  if (distS1 > 0 && distS1 < DISTANCIA_MIN_PINZA_CM) {
    enPulsoBusqueda = false;
    detenerMotores();
    ultimoEstado = "MUY_CERCA_RETROCEDIENDO";
    reportarTelemetria(true);
    if (!decisionExternaJava) {
      retrocederRecto();
      esperarAtendiendoComandos(180);
      detenerMotores();
    }
    return;
  }

  if (distS1 > 0 && distS1 <= UMBRAL_DETECCION_CM) {
    enPulsoBusqueda = false;
    detenerMotores();
    ultimoEstado = "ELEMENTO_DETECTADO_S1";
    reportarTelemetria(true);

    TipoObjeto tipo = clasificarElementoEnFrente(distS1);

    if (!decisionExternaJava) {
      if (tipo == OBJETO_PARED) {
        esquivarParedMuchoDerecha();
      } else if (tipo == OBJETO_CANICA) {
        long distActual = leerSensor1Navegacion();
        if (distActual >= DISTANCIA_MIN_PINZA_CM && distActual <= DISTANCIA_OBJETIVO_CM) {
          ejecutarCapturaYRegistroEnSensor2(false);
        } else {
          aproximarObjetivo();
        }
      } else {
        buscarConMovimiento();
      }
    }
    return;
  }

  enPulsoBusqueda = false;
  ultimoEstado = "AVANZANDO_RECTO";
  avanzarRecto();
}

void procesarLineaComando(String linea) {
  linea.trim();
  if (linea.length() == 0) return;

  String upper = linea;
  upper.toUpperCase();

  if (upper == "CMD:CAPTURAR_CANICA") {
    ejecutarCapturaYRegistroEnSensor2(true);
  } else if (upper == "CMD:ESQUIVAR_PARED") {
    esquivarParedMuchoDerecha();
  } else if (upper == "CMD:APROXIMAR") {
    aproximarObjetivo();
  } else if (upper == "CMD:BUSCAR") {
    buscarConMovimiento();
  } else if (upper == "CMD:JAVA_AUTONOMO_ON") {
    decisionExternaJava = true;
    modoAutonomo = true;
    ultimoEstado = "MODO_AUTONOMO";
    reportarTelemetria(true);
    logMsg("JAVA_AUTONOMO_ON");
  } else if (upper == "CMD:JAVA_AUTONOMO_OFF") {
    decisionExternaJava = false;
    logMsg("JAVA_AUTONOMO_OFF");
  } else if (linea.length() == 1) {
    procesarCaracter(linea.charAt(0));
  }
}

void procesarCaracter(char comando) {
  comando = toupper(comando);

  switch (comando) {
    case 'A':
      modoAutonomo = true;
      enPulsoBusqueda = false;
      ultimoEstado = "MODO_AUTONOMO";
      reportarTelemetria(true);
      logMsg("MODO_AUTONOMO_ON");
      break;

    case 'M':
      modoAutonomo = false;
      enPulsoBusqueda = false;
      detenerMotores();
      posicionReposoBrazo();
      ultimoEstado = "MODO_MANUAL";
      reportarTelemetria(true);
      logMsg("MODO_MANUAL_ON");
      break;

    case 'W':
      detenerMotores();
      clasificarElementoEnFrente(leerSensor1Navegacion());
      break;

    case 'T': {
      long dCaida = -1;
      bool ok = detectarCaidaEnSensor2(dCaida);
      logMsg(ok ? ("PRUEBA_S2_CAIDA:" + String(dCaida)) : "PRUEBA_S2_SIN_CAIDA");
      break;
    }

    case 'F': if (!modoAutonomo) { ultimoEstado = "AVANZAR_MAN"; avanzarRecto(); } break;
    case 'B': if (!modoAutonomo) { ultimoEstado = "RETROCEDER_MAN"; retrocederRecto(); } break;
    case 'L': if (!modoAutonomo) { ultimoEstado = "IZQUIERDA_MAN"; girarIzquierda(); } break;
    case 'R': if (!modoAutonomo) { ultimoEstado = "DERECHA_MAN"; girarDerecha(); } break;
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
        procesarLineaComando(bufferSerialJava);
        bufferSerialJava = "";
      }
    } else {
      bufferSerialJava += c;
    }
  }

  while (bluetooth.available() > 0) {
    char c = (char)bluetooth.read();
    if (c == '\n' || c == '\r') {
      if (bufferBluetooth.length() > 0) {
        procesarLineaComando(bufferBluetooth);
        bufferBluetooth = "";
      }
    } else {
      bufferBluetooth += c;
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
  logMsg("ORQUITA_LISTO_AJUSTADO");
}

void loop() {
  leerComandos();

  if (modoAutonomo) {
    long dist = leerSensor1Navegacion();
    ejecutarLogicaNavegacion(dist);
  } else {
    reportarTelemetria(false);
  }

  delay(20);
}