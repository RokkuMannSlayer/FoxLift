#include <SoftwareSerial.h>
#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

// --- 1. COMUNICACION BLUETOOTH (HC-06 en pines 10 y 11, sin EN ni STATE) ---
const int PIN_BT_RX = 10;
const int PIN_BT_TX = 11;
SoftwareSerial bluetooth(PIN_BT_RX, PIN_BT_TX);

// --- 2. SERVOMOTORES (PCA9685 por I2C en A4/A5) ---
Adafruit_PWMServoDriver pca = Adafruit_PWMServoDriver(0x40);
const int PIN_PCA_OE = 2; // LOW habilita PWM
#define SERVOMIN 150
#define SERVOMAX 600

const int SERVO_BASE      = 0;
const int SERVO_ESLABON_1 = 1;
const int SERVO_ESLABON_2 = 3;
const int SERVO_ESLABON_3 = 4;
const int SERVO_QUINTO    = 12; // Garra / pinza

// =========================================================================
// POSICIONES BASE EDITABLES (MODIFICA AQUI Y CAMBIA LA POSTURA Y DESCARGA)
// =========================================================================
const int BASE_REPOSO       = 85;
const int ESLABON1_REPOSO   = 110;
const int ESLABON2_REPOSO   = 140;
const int ESLABON3_REPOSO   = 130;

const int BASE_CAPTURA      = 85;
const int ESLABON1_ATRAPAR  = 45;
const int ESLABON2_ATRAPAR  = 145;
const int ESLABON3_ATRAPAR  = 90;

// Posicion de descarga/soltar: primero 3 eslabones, luego rotar base, luego abrir garra
const int ESLABON1_SOLTAR   = 110;
const int ESLABON2_SOLTAR   = 140;
const int ESLABON3_SOLTAR   = 130;
const int BASE_SOLTAR_GRADO = 155; // Angulo base de destino al soltar (o giro 360 si se usa pulso continuo)
const bool USAR_GIRO_360_SOLTAR = false; // true = pulso continuo en BASE; false = mover a BASE_SOLTAR_GRADO

const int GARRA_ABIERTA     = 180;
const int GARRA_CERRADA     = 150;

const int PULSO_BASE_GIRO_360               = 315;
const unsigned long TIEMPO_GIRO_BASE_360_MS = 950;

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

// --- 5. PARAMETROS DE NAVEGACION, FRENADO LEJANO Y BARRIDO AMPLIO ---
const int DISTANCIA_MIN_PINZA_CM   = 3;
const int DISTANCIA_OBJETIVO_CM    = 7;
const int UMBRAL_FRENADO_CAMPO_CM  = 34; // Frena un poco mas lejos para ganar campo y no chocar
const int UMBRAL_DETECCION_CM      = 34;
const int UMBRAL_FRENTE_LIBRE_CM   = 40;
const int UMBRAL_PARED_CM          = 36;
const int TOLERANCIA_ESTABLE_CM    = 7;
const int MAX_PASOS_ESQUIVE_EXTRA  = 14;

const int UMBRAL_CAIDA_S2_CM          = 22;
const unsigned long VENTANA_CAIDA_S2_MS = 1800;

const int VEL_AVANCE_BASE     = 180;
const int VEL_APROX_LENTA     = 135;
const int VEL_GIRO_BASE       = 175;
const int VEL_GIRO_FORZADO    = 230;
int offsetLadoA = 0;
int offsetLadoB = 0;

// Barrido mas amplio de lado a lado con multiples registros
const unsigned long TIEMPO_BARRIDO_EXTREMO_MS = 480;
const unsigned long TIEMPO_BARRIDO_MEDIO_MS   = 240;
const unsigned long PAUSA_ASENTAMIENTO_MS     = 110;
const unsigned long TIEMPO_ESQUIVE_ATRAS_MS   = 380;
const unsigned long TIEMPO_RETROCESO_PASO_MS  = 220;
const unsigned long TIEMPO_GIRO_FORZADO_MS    = 1350;
const unsigned long TIEMPO_PASO_FORZADO_MS    = 340;
const unsigned long TIEMPO_APROX_LENTA_MS     = 75;
const unsigned long COOLDOWN_BUSQUEDA_MS      = 90;
const unsigned long PULSO_BUSQUEDA_MS         = 220;
const unsigned long INTERVALO_TELEMETRIA_MS   = 500;
const unsigned long TIMEOUT_ORDEN_SERVIDOR_MS = 1800;

enum TipoObjeto {
  OBJETO_NINGUNO,
  OBJETO_CANICA,
  OBJETO_PARED
};

bool modoAutonomo = false;
bool decisionExternaJava = true;
bool tuvoObjetivoCerca = false;
unsigned long ultimoPulsoBusqueda = 0;
bool enPulsoBusqueda = false;
unsigned long ultimaTelemetria = 0;
unsigned long ultimoComandoServidorMs = 0;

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
void aproximarObjetivoLento();
void retrocederPorPerdidaOEncima(const char* motivo);
void buscarConMovimiento();
void activarModoAutonomo(bool desdeJava);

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
  int valA = (pwmDer <= 0) ? 0 : constrain(pwmDer + offsetLadoA, 130, 255);
  int valB = (pwmIzq <= 0) ? 0 : constrain(pwmIzq + offsetLadoB, 130, 255);
  analogWrite(ENA, valA);
  analogWrite(ENB, valB);
}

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

void avanzarLentoAproximacion() {
  moverLadoA("ADELANTE");
  moverLadoB("ADELANTE");
  int pwmDer = constrain(VEL_APROX_LENTA + offsetLadoA, 130, 195);
  int pwmIzq = constrain(VEL_APROX_LENTA + offsetLadoB, 130, 195);
  analogWrite(ENA, pwmDer);
  analogWrite(ENB, pwmIzq);
  esperarAtendiendoComandos(TIEMPO_APROX_LENTA_MS);
  detenerMotores();
  esperarAtendiendoComandos(45);
}

void retrocederRecto(int vel = VEL_AVANCE_BASE, unsigned long ms = TIEMPO_RETROCESO_PASO_MS) {
  moverLadoA("ATRAS");
  moverLadoB("ATRAS");
  int pwmDer = constrain(vel + offsetLadoA, 135, 255);
  int pwmIzq = constrain(vel + offsetLadoB, 135, 255);
  analogWrite(ENA, pwmDer);
  analogWrite(ENB, pwmIzq);
  esperarAtendiendoComandos(ms);
  detenerMotores();
  esperarAtendiendoComandos(60);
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

void forzarGiroL298NEsquive(unsigned long duracionMs) {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, HIGH);

  int pwmDer = constrain(VEL_GIRO_FORZADO + offsetLadoA, 185, 255);
  int pwmIzq = constrain(VEL_GIRO_FORZADO + offsetLadoB, 185, 255);

  analogWrite(ENA, pwmDer);
  analogWrite(ENB, pwmIzq);

  esperarAtendiendoComandos(duracionMs);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);
}

void retrocederPorPerdidaOEncima(const char* motivo) {
  detenerMotores();
  ultimoEstado = "RETROCEDIENDO_AJUSTE";
  reportarTelemetria(true);
  reportarEvento("AJUSTE_DISTANCIA", motivo);
  retrocederRecto(VEL_AVANCE_BASE, TIEMPO_RETROCESO_PASO_MS);
  tuvoObjetivoCerca = false;
}

// --- BRAZO / SERVOMOTORES (PCA9685) ---
void escribirServo(int canal, int grados) {
  if (canal < 0 || canal > 15) return;
  grados = constrain(grados, 0, 180);
  anguloActualServo[canal] = grados;
  int pulso = map(grados, 0, 180, SERVOMIN, SERVOMAX);
  pca.setPWM(canal, 0, pulso);
}

void detenerPulsoBase() {
  pca.setPWM(SERVO_BASE, 0, 0);
}

void moverServoSuave(int canal, int destino, int paso = 2, int demoraMs = 15) {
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
  moverServoSuave(SERVO_ESLABON_1, ESLABON1_REPOSO);
  moverServoSuave(SERVO_ESLABON_2, ESLABON2_REPOSO);
  moverServoSuave(SERVO_ESLABON_3, ESLABON3_REPOSO);
  moverServoSuave(SERVO_QUINTO, GARRA_ABIERTA);
  escribirServo(SERVO_BASE, BASE_REPOSO);
}

// Orden estricto para llevar y soltar:
// 1) Acomodar los 3 eslabones
// 2) Rotar la base
// 3) Abrir la garra
void ejecutarSecuenciaSoltarEslabonesBaseAbrir() {
  // 1. Tres eslabones
  moverServoSuave(SERVO_ESLABON_1, ESLABON1_SOLTAR, 2, 16);
  moverServoSuave(SERVO_ESLABON_2, ESLABON2_SOLTAR, 2, 16);
  moverServoSuave(SERVO_ESLABON_3, ESLABON3_SOLTAR, 2, 16);
  esperarAtendiendoComandos(180);

  // 2. Rotar base
  if (USAR_GIRO_360_SOLTAR) {
    int pulsoGiro = constrain(PULSO_BASE_GIRO_360, SERVOMIN, SERVOMAX);
    pca.setPWM(SERVO_BASE, 0, pulsoGiro);
    esperarAtendiendoComandos(TIEMPO_GIRO_BASE_360_MS);
    detenerPulsoBase();
  } else {
    moverServoSuave(SERVO_BASE, BASE_SOLTAR_GRADO, 2, 16);
  }
  esperarAtendiendoComandos(180);

  // 3. Abrir garra
  moverServoSuave(SERVO_QUINTO, GARRA_ABIERTA, 3, 14);
  esperarAtendiendoComandos(220);
}

void forzarSecuenciaServosCaptura() {
  pinMode(PIN_PCA_OE, OUTPUT);
  digitalWrite(PIN_PCA_OE, LOW);

  escribirServo(SERVO_BASE, BASE_CAPTURA);
  moverServoLentoCaptura(SERVO_QUINTO, GARRA_ABIERTA);
  moverServoLentoCaptura(SERVO_ESLABON_1, ESLABON1_ATRAPAR);
  moverServoLentoCaptura(SERVO_ESLABON_2, ESLABON2_ATRAPAR);
  moverServoLentoCaptura(SERVO_ESLABON_3, ESLABON3_ATRAPAR);
  delay(250);

  moverServoLentoCaptura(SERVO_QUINTO, GARRA_CERRADA);
  delay(450);

  ejecutarSecuenciaSoltarEslabonesBaseAbrir();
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

// --- BARRIDO AMPLIO LADO A LADO CON MULTIPLES REGISTROS ---
long pasoBarridoYRegistrar(const char* etiqueta, bool girarIzq, unsigned long msGiro) {
  if (girarIzq) {
    girarIzquierda();
  } else {
    girarDerecha();
  }
  esperarAtendiendoComandos(msGiro);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);

  long d = leerSensor1Navegacion();
  logMsg("BARRIDO_MUESTRA;PASO:" + String(etiqueta) + ";DIST:" + String(d));
  return d;
}

TipoObjeto clasificarElementoEnFrente(long distCentro) {
  ultimoEstado = "BARRIDO_AMPLIO_PRECISION";
  reportarTelemetria(true);

  long izqLejos = pasoBarridoYRegistrar("IZQ_LEJOS", true, TIEMPO_BARRIDO_EXTREMO_MS);
  long izqMedio = pasoBarridoYRegistrar("IZQ_MEDIO", false, TIEMPO_BARRIDO_MEDIO_MS);

  // Regresar al centro
  girarDerecha();
  esperarAtendiendoComandos(TIEMPO_BARRIDO_MEDIO_MS);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);
  logMsg("BARRIDO_MUESTRA;PASO:CENTRO;DIST:" + String(distCentro));

  long derMedio = pasoBarridoYRegistrar("DER_MEDIO", false, TIEMPO_BARRIDO_MEDIO_MS);
  long derLejos = pasoBarridoYRegistrar("DER_LEJOS", false, TIEMPO_BARRIDO_MEDIO_MS);

  // Regresar al centro
  girarIzquierda();
  esperarAtendiendoComandos(TIEMPO_BARRIDO_EXTREMO_MS);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);

  logMsg("ANALISIS;IZQ:" + String(izqLejos) +
         ";IZQ_M:" + String(izqMedio) +
         ";CEN:" + String(distCentro) +
         ";DER_M:" + String(derMedio) +
         ";DER:" + String(derLejos));

  int detecciones = 0;
  if (izqLejos > 0 && izqLejos <= UMBRAL_PARED_CM) detecciones++;
  if (izqMedio > 0 && izqMedio <= UMBRAL_PARED_CM) detecciones++;
  if (distCentro > 0 && distCentro <= UMBRAL_PARED_CM) detecciones++;
  if (derMedio > 0 && derMedio <= UMBRAL_PARED_CM) detecciones++;
  if (derLejos > 0 && derLejos <= UMBRAL_PARED_CM) detecciones++;

  bool paredContinua = (detecciones >= 4) ||
                       ((izqMedio > 0 && izqMedio <= UMBRAL_PARED_CM) &&
                        (distCentro > 0 && distCentro <= UMBRAL_PARED_CM) &&
                        (derMedio > 0 && derMedio <= UMBRAL_PARED_CM));

  if (paredContinua) {
    ultimoEstado = "DETECTADO_PARED";
    reportarEvento("CLASIFICACION", "PARED_BARRIDO_AMPLIO:" + String(detecciones));
    return OBJETO_PARED;
  }

  if (detecciones >= 1 && detecciones <= 3) {
    ultimoEstado = "DETECTADO_OBJETO_PUNTUAL";
    reportarEvento("CLASIFICACION", "OBJETO_PUNTUAL:" + String(detecciones));
    return OBJETO_CANICA;
  }

  ultimoEstado = "SIN_OBJETIVO";
  reportarEvento("CLASIFICACION", "NINGUNO");
  return OBJETO_NINGUNO;
}

// --- ESQUIVE: RETROCEDE Y GIRA CON FUERZA A LA DERECHA (L298N) ---
void esquivarParedMuchoDerecha() {
  ultimoEstado = "RETROCEDE_Y_GIRO_DERECHA";
  reportarTelemetria(true);
  reportarEvento("NAVEGACION", "RETROCEDER_Y_GIRO_FUERZA_DERECHA");

  posicionReposoBrazo();
  tuvoObjetivoCerca = false;

  retrocederRecto(max(VEL_AVANCE_BASE, 195), TIEMPO_ESQUIVE_ATRAS_MS);
  forzarGiroL298NEsquive(TIEMPO_GIRO_FORZADO_MS);

  int pasosExtra = 0;
  while (pasosExtra < MAX_PASOS_ESQUIVE_EXTRA) {
    long distFrente = leerSensor1Navegacion();
    if (distFrente <= 0 || distFrente > UMBRAL_FRENTE_LIBRE_CM) {
      ultimoEstado = "ESQUIVE_DERECHA_OK";
      reportarTelemetria(true);
      reportarEvento("NAVEGACION", "FRENTE_LIBRE_DERECHA:" + String(pasosExtra));
      return;
    }

    forzarGiroL298NEsquive(TIEMPO_PASO_FORZADO_MS);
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
    avanzarLentoAproximacion();
  }
}

void aproximarObjetivoLento() {
  ultimoEstado = "APROXIMANDO_LENTO";
  reportarTelemetria(true);
  avanzarLentoAproximacion();
}

bool confirmarDistanciaEnS1(long &distanciaConfirmada) {
  long lecturas[3];
  int validas = 0;

  for (int i = 0; i < 3; i++) {
    long d = leerSensor1Navegacion();
    if (d >= 2 && d <= DISTANCIA_OBJETIVO_CM) {
      lecturas[validas++] = d;
    }
    if (i < 2) {
      esperarAtendiendoComandos(20);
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

  tuvoObjetivoCerca = false;
  ultimoEstado = "CAPTURANDO_SERVOS";
  reportarTelemetria(true);
  reportarEvento("CAPTURA", "ATRAPAR_DIST_S1:" + String(distS1Confirmada));

  forzarSecuenciaServosCaptura();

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

void ejecutarLogicaNavegacion(long distS1) {
  if (distS1 <= 0 && tuvoObjetivoCerca) {
    retrocederPorPerdidaOEncima("PERDIDA_TRAS_CERCA");
    return;
  }

  if (distS1 >= 2 && distS1 <= DISTANCIA_OBJETIVO_CM) {
    detenerMotores();
    enPulsoBusqueda = false;
    tuvoObjetivoCerca = true;
    ultimoEstado = "ELEMENTO_DETECTADO_CAPTURA";
    reportarTelemetria(true);
    ejecutarCapturaYRegistroEnSensor2(false);
    return;
  }

  if (distS1 > 0 && distS1 < DISTANCIA_MIN_PINZA_CM) {
    detenerMotores();
    enPulsoBusqueda = false;
    tuvoObjetivoCerca = true;
    ultimoEstado = "MUY_CERCA_RETROCEDIENDO";
    reportarTelemetria(true);
    retrocederPorPerdidaOEncima("MENOR_A_3CM");
    return;
  }

  // Frena un poco mas lejos (UMBRAL_FRENADO_CAMPO_CM) para tener mas campo y no chocar
  if (distS1 > DISTANCIA_OBJETIVO_CM && distS1 <= UMBRAL_FRENADO_CAMPO_CM) {
    detenerMotores();
    enPulsoBusqueda = false;
    if (distS1 <= 12) {
      tuvoObjetivoCerca = true;
    }
    ultimoEstado = "FRENADO_CAMPO_ESCANEO";
    reportarTelemetria(true);

    TipoObjeto tipo = clasificarElementoEnFrente(distS1);

    if (tipo == OBJETO_PARED) {
      esquivarParedMuchoDerecha();
    } else if (tipo == OBJETO_CANICA) {
      aproximarObjetivoLento();
    } else {
      buscarConMovimiento();
    }
    return;
  }

  enPulsoBusqueda = false;
  ultimoEstado = "AVANZANDO_RECTO";
  avanzarRecto();
}

void activarModoAutonomo(bool desdeJava) {
  bool yaEstabaActivo = modoAutonomo;
  modoAutonomo = true;
  if (desdeJava) {
    decisionExternaJava = true;
  }
  ultimoComandoServidorMs = millis();

  if (!yaEstabaActivo) {
    enPulsoBusqueda = false;
    tuvoObjetivoCerca = false;
    ultimoEstado = "MODO_AUTONOMO";
    reportarTelemetria(true);
    logMsg(desdeJava ? "JAVA_AUTONOMO_ON" : "MODO_AUTONOMO_ON");
  }
}

void procesarLineaComando(String linea) {
  linea.trim();
  if (linea.length() == 0) return;

  String upper = linea;
  upper.toUpperCase();

  if (upper == "CMD:CAPTURAR_CANICA") {
    ultimoComandoServidorMs = millis();
    ejecutarCapturaYRegistroEnSensor2(true);
  } else if (upper == "CMD:ESQUIVAR_PARED") {
    ultimoComandoServidorMs = millis();
    esquivarParedMuchoDerecha();
  } else if (upper == "CMD:APROXIMAR") {
    ultimoComandoServidorMs = millis();
    if (ultimaDistS1 > 0 && ultimaDistS1 < DISTANCIA_MIN_PINZA_CM) {
      retrocederPorPerdidaOEncima("APROX_MENOR_3CM");
    } else {
      aproximarObjetivoLento();
    }
  } else if (upper == "CMD:BUSCAR") {
    ultimoComandoServidorMs = millis();
    if (ultimaDistS1 <= 0 && tuvoObjetivoCerca) {
      retrocederPorPerdidaOEncima("BUSCAR_PERDIDA_CERCA");
    } else {
      buscarConMovimiento();
    }
  } else if (upper == "CMD:JAVA_AUTONOMO_ON") {
    activarModoAutonomo(true);
  } else if (upper == "CMD:JAVA_AUTONOMO_OFF") {
    decisionExternaJava = false;
    modoAutonomo = false;
    enPulsoBusqueda = false;
    tuvoObjetivoCerca = false;
    detenerMotores();
    ultimoEstado = "MODO_MANUAL";
    reportarTelemetria(true);
    logMsg("JAVA_AUTONOMO_OFF");
  } else if (linea.length() == 1) {
    procesarCaracter(linea.charAt(0));
  }
}

void procesarCaracter(char comando) {
  comando = toupper(comando);

  switch (comando) {
    case 'A':
      activarModoAutonomo(false);
      break;

    case 'M':
      modoAutonomo = false;
      enPulsoBusqueda = false;
      tuvoObjetivoCerca = false;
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
  logMsg("ORQUITA_LISTO_CAPTURA_360");
}

void loop() {
  leerComandos();

  if (modoAutonomo) {
    long dist = leerSensor1Navegacion();
    bool sinOrdenRecienteDeJava = !decisionExternaJava || (millis() - ultimoComandoServidorMs >= TIMEOUT_ORDEN_SERVIDOR_MS);
    bool enVentanaCriticaCaptura = (dist >= 2 && dist <= DISTANCIA_OBJETIVO_CM) || (dist <= 0 && tuvoObjetivoCerca);

    if (sinOrdenRecienteDeJava || enVentanaCriticaCaptura) {
      ejecutarLogicaNavegacion(dist);
    }
  } else {
    reportarTelemetria(false);
  }

  delay(20);
}