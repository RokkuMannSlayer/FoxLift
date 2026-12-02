#include <SoftwareSerial.h>
#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

// --- 1. COMUNICACION BLUETOOTH (HC-06 en pines 10 y 11, sin EN ni STATE) ---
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

const int BASE_REPOSO         = 90;
const int BASE_COSTADO_SOLTAR = 0;
const int ESLABON1_REPOSO     = 40;
const int ESLABON2_REPOSO     = 110;
const int ESLABON3_REPOSO     = 90;
const int GARRA_ABIERTA       = 90;
const int GARRA_CERRADA       = 160;

const int ESLABON1_ATRAPAR    = 40;
const int ESLABON2_ATRAPAR    = 150;
const int ESLABON3_ATRAPAR    = 90;

const int ESLABON1_SOLTAR_COSTADO = 45;
const int ESLABON2_SOLTAR_COSTADO = 45;
const int ESLABON3_SOLTAR_COSTADO = 10;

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

// --- 5. PARAMETROS DE NAVEGACION Y DETECCION ---
const int DISTANCIA_MIN_PINZA_CM     = 4;
const int DISTANCIA_OBJETIVO_CM      = 9;
const int DISTANCIA_FRENO_GARRA_CM   = 9;
const int UMBRAL_DETECCION_CM        = 48;
const int UMBRAL_FRENTE_LIBRE_CM     = 52;
const int UMBRAL_PARED_CM            = 48;
const int TOLERANCIA_ESTABLE_CM      = 7;
const int MAX_PASOS_ESQUIVE_EXTRA    = 14;
const int MUESTRAS_PULSO_ULTRASONIDO = 3;
const int META_CANICAS_ESCAPE        = 3;

const int UMBRAL_CAIDA_S2_CM          = 24;
const unsigned long VENTANA_CAIDA_S2_MS = 2000;

const int VEL_AVANCE_BASE     = 215;
const int VEL_APROX_LENTA     = 165;
const int VEL_GIRO_BASE       = 210;
const int VEL_GIRO_FORZADO    = 255;
int offsetLadoA = 0;
int offsetLadoB = 0;

const unsigned long TIEMPO_GIRO_BARRIDO_MS       = 320;
const unsigned long PAUSA_ASENTAMIENTO_MS        = 110;
const unsigned long TIEMPO_ESQUIVE_ATRAS_MS      = 340;
const unsigned long TIEMPO_RETROCESO_PASO_MS     = 220;
const unsigned long TIEMPO_GIRO_FORZADO_MS       = 1300;
const unsigned long TIEMPO_PASO_FORZADO_MS       = 340;
const unsigned long TIEMPO_APROX_LENTA_MS        = 110;
const unsigned long TIEMPO_AVANCE_PASO_MS        = 340;
const unsigned long INTERVALO_CHEQUEO_AVANCE_MS  = 900;
const unsigned long TIEMPO_OSCILACION_CHEQUEO_MS = 110;
const unsigned long COOLDOWN_BUSQUEDA_MS         = 90;
const unsigned long PULSO_BUSQUEDA_MS            = 260;
const unsigned long INTERVALO_TELEMETRIA_MS      = 500;
const unsigned long TIMEOUT_ORDEN_SERVIDOR_MS    = 1800;

enum TipoObjeto {
  OBJETO_NINGUNO,
  OBJETO_CANICA,
  OBJETO_PARED
};

bool modoAutonomo = false;
bool modoEscape = false;
bool decisionExternaJava = true;
bool tuvoObjetivoCerca = false;
unsigned long ultimoPulsoBusqueda = 0;
bool enPulsoBusqueda = false;
unsigned long ultimaTelemetria = 0;
unsigned long ultimoComandoServidorMs = 0;
unsigned long ultimoChequeoAvanceMs = 0;

long ultimaDistS1 = -1;
long ultimaDistS2 = -1;
long ultimaDistActiva = -1;
char ultimoEstado[24] = "INICIO";
char sensorActivoNombre[7] = "S1";
int contadorCapturasSeguras = 0;
uint8_t anguloActualServo[16];
char bufferSerialJava[36];
uint8_t idxSerialJava = 0;
char bufferBluetooth[36];
uint8_t idxBluetooth = 0;

void leerComandos();
void ejecutarCapturaYRegistroEnSensor2(bool forzarSinValidarDistancia = false);
void esquivarParedMuchoDerecha();
void aproximarObjetivoLento();
void retrocederPorPerdidaOEncima(const char* motivo);
void buscarConMovimiento();
void activarModoAutonomo(bool desdeJava);
void avanzarConDeteccionPeriodica();
void moverServoSuave(int canal, int destino, int paso = 3, int demoraMs = 15);
void procesarLineaComando(char* linea);

void setEstado(const char* nuevoEstado) {
  strncpy(ultimoEstado, nuevoEstado, sizeof(ultimoEstado) - 1);
  ultimoEstado[sizeof(ultimoEstado) - 1] = '\0';
}

void setSensorActivo(const char* nombre) {
  strncpy(sensorActivoNombre, nombre, sizeof(sensorActivoNombre) - 1);
  sensorActivoNombre[sizeof(sensorActivoNombre) - 1] = '\0';
}

void enviarAmbos(const __FlashStringHelper* prefijo, long val1 = -999, long val2 = -999, int val3 = -999) {
  Serial.print(prefijo);
  bluetooth.print(prefijo);
  if (val1 != -999) {
    Serial.print(val1);
    bluetooth.print(val1);
  }
  if (val2 != -999) {
    Serial.print(F(";CAIDA_S2:"));
    bluetooth.print(F(";CAIDA_S2:"));
    Serial.print(val2);
    bluetooth.print(val2);
  }
  if (val3 != -999) {
    Serial.print(F(";CAPTURAS:"));
    bluetooth.print(F(";CAPTURAS:"));
    Serial.print(val3);
    bluetooth.print(val3);
  }
  Serial.println();
  bluetooth.println();
}

void logMsg(const __FlashStringHelper* msg) {
  Serial.println(msg);
  bluetooth.println(msg);
}

void reportarEvento(const __FlashStringHelper* categoria, const __FlashStringHelper* detalle) {
  Serial.print(F("EVENTO;"));
  Serial.print(categoria);
  Serial.print(F(";"));
  Serial.println(detalle);

  bluetooth.print(F("EVENTO;"));
  bluetooth.print(categoria);
  bluetooth.print(F(";"));
  bluetooth.println(detalle);
}

void reportarTelemetria(bool forzar = false) {
  unsigned long ahora = millis();
  if (!forzar && (ahora - ultimaTelemetria < INTERVALO_TELEMETRIA_MS)) {
    return;
  }
  ultimaTelemetria = ahora;

  Serial.print(F("TELEMETRIA;MODO:"));
  Serial.print(modoAutonomo ? F("AUTO") : F("MAN"));
  Serial.print(F(";S1:"));
  Serial.print(ultimaDistS1);
  Serial.print(F(";S2:"));
  Serial.print(ultimaDistS2);
  Serial.print(F(";DIST:"));
  Serial.print(ultimaDistActiva);
  Serial.print(F(";SENSOR:"));
  Serial.print(sensorActivoNombre);
  Serial.print(F(";CAPTURAS:"));
  Serial.print(contadorCapturasSeguras);
  Serial.print(F(";ESTADO:"));
  Serial.println(ultimoEstado);

  bluetooth.print(F("TELEMETRIA;MODO:"));
  bluetooth.print(modoAutonomo ? F("AUTO") : F("MAN"));
  bluetooth.print(F(";S1:"));
  bluetooth.print(ultimaDistS1);
  bluetooth.print(F(";S2:"));
  bluetooth.print(ultimaDistS2);
  bluetooth.print(F(";DIST:"));
  bluetooth.print(ultimaDistActiva);
  bluetooth.print(F(";SENSOR:"));
  bluetooth.print(sensorActivoNombre);
  bluetooth.print(F(";CAPTURAS:"));
  bluetooth.print(contadorCapturasSeguras);
  bluetooth.print(F(";ESTADO:"));
  bluetooth.println(ultimoEstado);
}

void esperarAtendiendoComandos(unsigned long ms) {
  unsigned long inicio = millis();
  while (millis() - inicio < ms) {
    leerComandos();
    delay(5);
  }
}

void aplicarVelocidad(int pwmDer, int pwmIzq) {
  int valA = (pwmDer <= 0) ? 0 : constrain(pwmDer + offsetLadoA, 165, 255);
  int valB = (pwmIzq <= 0) ? 0 : constrain(pwmIzq + offsetLadoB, 165, 255);

  analogWrite(ENA, valA);
  analogWrite(ENB, valB);
}

void moverLadoA(uint8_t modo) {
  if (modo == 1) {
    digitalWrite(IN1, HIGH);
    digitalWrite(IN2, LOW);
  } else if (modo == 2) {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, HIGH);
  } else {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
  }
}

void moverLadoB(uint8_t modo) {
  if (modo == 1) {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, HIGH);
  } else if (modo == 2) {
    digitalWrite(IN3, HIGH);
    digitalWrite(IN4, LOW);
  } else {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, LOW);
  }
}

void detenerMotores() {
  moverLadoA(0);
  moverLadoB(0);
  analogWrite(ENA, 0);
  analogWrite(ENB, 0);
}

void avanzarRecto() {
  moverLadoA(1);
  moverLadoB(1);
  aplicarVelocidad(VEL_AVANCE_BASE, VEL_AVANCE_BASE);
}

void avanzarLentoAproximacion() {
  moverLadoA(1);
  moverLadoB(1);
  int pwmDer = constrain(VEL_APROX_LENTA + offsetLadoA, 160, 235);
  int pwmIzq = constrain(VEL_APROX_LENTA + offsetLadoB, 160, 235);
  analogWrite(ENA, pwmDer);
  analogWrite(ENB, pwmIzq);
  esperarAtendiendoComandos(TIEMPO_APROX_LENTA_MS);
  detenerMotores();
  esperarAtendiendoComandos(45);
}

void retrocederRecto(int vel = VEL_AVANCE_BASE, unsigned long ms = TIEMPO_RETROCESO_PASO_MS) {
  moverLadoA(2);
  moverLadoB(2);
  int pwmDer = constrain(vel + offsetLadoA, 170, 255);
  int pwmIzq = constrain(vel + offsetLadoB, 170, 255);
  analogWrite(ENA, pwmDer);
  analogWrite(ENB, pwmIzq);
  esperarAtendiendoComandos(ms);
  detenerMotores();
  esperarAtendiendoComandos(60);
}

void girarIzquierda() {
  moverLadoA(1);
  moverLadoB(2);
  aplicarVelocidad(VEL_GIRO_BASE, VEL_GIRO_BASE);
}

void girarDerecha() {
  moverLadoA(2);
  moverLadoB(1);
  aplicarVelocidad(VEL_GIRO_BASE, VEL_GIRO_BASE);
}

void forzarGiroL298NEsquive(unsigned long duracionMs) {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, HIGH);

  int pwmDer = constrain(VEL_GIRO_FORZADO + offsetLadoA, 210, 255);
  int pwmIzq = constrain(VEL_GIRO_FORZADO + offsetLadoB, 210, 255);

  analogWrite(ENA, pwmDer);
  analogWrite(ENB, pwmIzq);

  esperarAtendiendoComandos(duracionMs);
  detenerMotores();
  esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);
}

void retrocederPorPerdidaOEncima(const __FlashStringHelper* motivo) {
  detenerMotores();
  setEstado("RETROCEDIENDO_AJUSTE");
  reportarTelemetria(true);
  reportarEvento(F("AJUSTE_DISTANCIA"), motivo);
  retrocederRecto(VEL_AVANCE_BASE, TIEMPO_RETROCESO_PASO_MS);
  tuvoObjetivoCerca = false;
}

void escribirServo(int canal, int grados) {
  if (canal < 0 || canal > 15) return;
  grados = constrain(grados, 0, 180);
  anguloActualServo[canal] = (uint8_t)grados;
  int pulso = map(grados, 0, 180, SERVOMIN, SERVOMAX);
  pca.setPWM(canal, 0, pulso);
}

void moverServoSuave(int canal, int destino, int paso, int demoraMs) {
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
  moverServoSuave(SERVO_ESLABON_1, ESLABON1_REPOSO, 3, 15);
  moverServoSuave(SERVO_ESLABON_2, ESLABON2_REPOSO, 3, 15);
  moverServoSuave(SERVO_ESLABON_3, ESLABON3_REPOSO, 3, 15);
  moverServoSuave(SERVO_QUINTO, GARRA_ABIERTA, 3, 15);
  moverServoSuave(SERVO_BASE, BASE_REPOSO, 3, 15);
}

void forzarSecuenciaServosCaptura() {
  pinMode(PIN_PCA_OE, OUTPUT);
  digitalWrite(PIN_PCA_OE, LOW);

  moverServoLentoCaptura(SERVO_ESLABON_1, ESLABON1_ATRAPAR);
  moverServoLentoCaptura(SERVO_ESLABON_2, ESLABON2_ATRAPAR);
  moverServoLentoCaptura(SERVO_ESLABON_3, ESLABON3_ATRAPAR);
  delay(250);

  moverServoLentoCaptura(SERVO_QUINTO, GARRA_CERRADA);
  delay(450);

  moverServoSuave(SERVO_ESLABON_3, ESLABON3_SOLTAR_COSTADO, 2, 16);
  moverServoSuave(SERVO_ESLABON_1, ESLABON1_SOLTAR_COSTADO, 2, 16);
  moverServoSuave(SERVO_ESLABON_2, ESLABON2_SOLTAR_COSTADO, 2, 16);
  delay(150);

  moverServoSuave(SERVO_BASE, BASE_COSTADO_SOLTAR, 3, 14);
  delay(200);
  moverServoSuave(SERVO_QUINTO, GARRA_ABIERTA, 3, 14);
  delay(250);
}

long obtenerDistancia(int pinTrig, int pinEcho) {
  long muestras[MUESTRAS_PULSO_ULTRASONIDO];
  int n = 0;

  for (int i = 0; i < MUESTRAS_PULSO_ULTRASONIDO; i++) {
    digitalWrite(pinTrig, LOW);
    delayMicroseconds(2);
    digitalWrite(pinTrig, HIGH);
    delayMicroseconds(10);
    digitalWrite(pinTrig, LOW);

    long duracion = pulseIn(pinEcho, HIGH, 26000);
    if (duracion > 0) {
      long cm = duracion / 58;
      if (cm >= 2 && cm <= 160) {
        muestras[n++] = cm;
      }
    }
    if (i < MUESTRAS_PULSO_ULTRASONIDO - 1) delay(5);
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

  if (muestras[0] <= UMBRAL_DETECCION_CM) {
    return muestras[0];
  }
  return muestras[n / 2];
}

long leerSensor1Navegacion() {
  long d1 = obtenerDistancia(TRIG_SENSOR_1, ECHO_SENSOR_1);
  ultimaDistS1 = d1;
  ultimaDistActiva = d1;
  setSensorActivo((d1 > 0) ? "S1" : "NINGUNO");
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

TipoObjeto clasificarElementoEnFrente(long distCentro) {
  setEstado("ANALIZANDO_ELEMENTO");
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

  Serial.print(F("ANALISIS;IZQ:"));
  Serial.print(distIzq);
  Serial.print(F(";CEN:"));
  Serial.print(distCentro);
  Serial.print(F(";DER:"));
  Serial.println(distDer);

  bluetooth.print(F("ANALISIS;IZQ:"));
  bluetooth.print(distIzq);
  bluetooth.print(F(";CEN:"));
  bluetooth.print(distCentro);
  bluetooth.print(F(";DER:"));
  bluetooth.println(distDer);

  bool hayIzq = (distIzq > 0 && distIzq <= UMBRAL_PARED_CM);
  bool hayDer = (distDer > 0 && distDer <= UMBRAL_PARED_CM);
  bool hayCen = (distCentro > 0 && distCentro <= UMBRAL_PARED_CM);

  bool superficieAmpliaConstante = hayCen && hayIzq && hayDer &&
                                    (abs(distIzq - distCentro) <= 8) &&
                                    (abs(distDer - distCentro) <= 8);

  if (superficieAmpliaConstante || (hayCen && hayIzq && hayDer)) {
    setEstado("DETECTADO_PARED");
    reportarEvento(F("CLASIFICACION"), F("PARED"));
    return OBJETO_PARED;
  }

  if (hayCen && !hayIzq && !hayDer) {
    setEstado("DETECTADO_OBJETO_CENTRO");
    reportarEvento(F("CLASIFICACION"), F("OBJETO_PUNTUAL"));
    return OBJETO_CANICA;
  }

  if (hayIzq && !hayDer) {
    setEstado("OBJETO_A_LA_IZQUIERDA");
    reportarEvento(F("CLASIFICACION"), F("OBJETO_IZQ"));
    girarIzquierda();
    esperarAtendiendoComandos(TIEMPO_GIRO_BARRIDO_MS / 2);
    detenerMotores();
    esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);
    return OBJETO_CANICA;
  }

  if (hayDer && !hayIzq) {
    setEstado("OBJETO_A_LA_DERECHA");
    reportarEvento(F("CLASIFICACION"), F("OBJETO_DER"));
    girarDerecha();
    esperarAtendiendoComandos(TIEMPO_GIRO_BARRIDO_MS / 2);
    detenerMotores();
    esperarAtendiendoComandos(PAUSA_ASENTAMIENTO_MS);
    return OBJETO_CANICA;
  }

  setEstado("SIN_OBJETIVO");
  reportarEvento(F("CLASIFICACION"), F("NINGUNO"));
  return OBJETO_NINGUNO;
}

void esquivarParedMuchoDerecha() {
  setEstado("RETROCEDE_Y_GIRO_DER");
  reportarTelemetria(true);
  reportarEvento(F("NAVEGACION"), F("RETROCEDER_Y_GIRO_FUERZA_DERECHA"));

  posicionReposoBrazo();
  tuvoObjetivoCerca = false;

  digitalWrite(IN1, LOW);
  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, HIGH);
  digitalWrite(IN4, LOW);
  analogWrite(ENA, constrain(VEL_AVANCE_BASE + offsetLadoA, 190, 255));
  analogWrite(ENB, constrain(VEL_AVANCE_BASE + offsetLadoB, 190, 255));
  esperarAtendiendoComandos(TIEMPO_ESQUIVE_ATRAS_MS);
  detenerMotores();
  esperarAtendiendoComandos(80);

  forzarGiroL298NEsquive(TIEMPO_GIRO_FORZADO_MS);

  int pasosExtra = 0;
  while (pasosExtra < MAX_PASOS_ESQUIVE_EXTRA) {
    long distFrente = leerSensor1Navegacion();
    if (distFrente <= 0 || distFrente > UMBRAL_FRENTE_LIBRE_CM) {
      setEstado("ESQUIVE_DERECHA_OK");
      reportarTelemetria(true);
      enviarAmbos(F("EVENTO;NAVEGACION;FRENTE_LIBRE_DERECHA:"), pasosExtra);
      return;
    }

    forzarGiroL298NEsquive(TIEMPO_PASO_FORZADO_MS);
    pasosExtra++;
  }

  setEstado("ESQUIVE_DERECHA_FIN");
  reportarTelemetria(true);
  enviarAmbos(F("EVENTO;NAVEGACION;FIN_GIRO_DERECHA:"), pasosExtra);
}

void buscarConMovimiento() {
  setEstado(modoEscape ? "ESCAPE_BUSCANDO_SALIDA" : "BUSCANDO_MOVIMIENTO");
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
  if (modoEscape) {
    setEstado("ESCAPE_BUSCANDO_SALIDA");
    avanzarConDeteccionPeriodica();
    return;
  }
  setEstado("APROXIMANDO_LENTO");
  reportarTelemetria(true);
  avanzarLentoAproximacion();
}

void avanzarConDeteccionPeriodica() {
  setEstado(modoEscape ? "ESCAPE_BUSCANDO_SALIDA" : "AVANZANDO_CON_CHEQUEO");
  avanzarRecto();
  esperarAtendiendoComandos(TIEMPO_AVANCE_PASO_MS);
  detenerMotores();

  unsigned long ahora = millis();
  if (ahora - ultimoChequeoAvanceMs >= INTERVALO_CHEQUEO_AVANCE_MS) {
    ultimoChequeoAvanceMs = ahora;
    setEstado("CHEQUEO_CERCANIA");
    reportarTelemetria(true);

    girarDerecha();
    esperarAtendiendoComandos(TIEMPO_OSCILACION_CHEQUEO_MS);
    detenerMotores();
    long dDer = leerSensor1Navegacion();
    if (!modoEscape && dDer > 0 && dDer <= UMBRAL_DETECCION_CM) {
      return;
    }

    girarIzquierda();
    esperarAtendiendoComandos(TIEMPO_OSCILACION_CHEQUEO_MS * 2);
    detenerMotores();
    long dIzq = leerSensor1Navegacion();
    if (!modoEscape && dIzq > 0 && dIzq <= UMBRAL_DETECCION_CM) {
      return;
    }

    girarDerecha();
    esperarAtendiendoComandos(TIEMPO_OSCILACION_CHEQUEO_MS);
    detenerMotores();
  }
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
  if (modoEscape && !forzarSinValidarDistancia) {
    setEstado("ESCAPE_BUSCANDO_SALIDA");
    return;
  }

  detenerMotores();
  esperarAtendiendoComandos(70);

  long distS1Confirmada = ultimaDistS1;
  if (!forzarSinValidarDistancia && !confirmarDistanciaEnS1(distS1Confirmada)) {
    setEstado("CAPTURA_NO_CONFIRMADA");
    reportarTelemetria(true);
    reportarEvento(F("CAPTURA"), F("CANCELADA_DIST_S1"));
    return;
  }

  tuvoObjetivoCerca = false;
  setEstado("CAPTURANDO_COSTADO");
  reportarTelemetria(true);
  enviarAmbos(F("EVENTO;CAPTURA;ATRAPAR_Y_SOLTAR_COSTADO:"), distS1Confirmada);

  forzarSecuenciaServosCaptura();

  long distCaidaS2 = -1;
  bool cayo = detectarCaidaEnSensor2(distCaidaS2);

  posicionReposoBrazo();

  if (cayo) {
    contadorCapturasSeguras++;
    setEstado("CAIDA_REGISTRADA_S2");
    reportarTelemetria(true);
    enviarAmbos(F("REGISTRO;DIST_S1:"), distS1Confirmada, distCaidaS2, contadorCapturasSeguras);

    if (contadorCapturasSeguras >= META_CANICAS_ESCAPE) {
      modoEscape = true;
      setEstado("ESCAPE_BUSCANDO_SALIDA");
      reportarTelemetria(true);
      reportarEvento(F("MODO_ESCAPE"), F("META_3_CANICAS_ALCANZADA"));
    }
  } else {
    setEstado("SIN_CAIDA_EN_SENSOR2");
    reportarTelemetria(true);
    reportarEvento(F("CAPTURA"), F("NO_DETECTADA_CAIDA_S2"));
  }
}

void ejecutarLogicaNavegacion(long distS1) {
  if (modoEscape) {
    setEstado("ESCAPE_BUSCANDO_SALIDA");
    if (distS1 > 0 && distS1 <= UMBRAL_PARED_CM) {
      esquivarParedMuchoDerecha();
    } else {
      avanzarConDeteccionPeriodica();
    }
    return;
  }

  if (distS1 <= 0 && tuvoObjetivoCerca) {
    retrocederPorPerdidaOEncima(F("PERDIDA_TRAS_CERCA"));
    return;
  }

  if (distS1 > 0 && distS1 <= DISTANCIA_FRENO_GARRA_CM) {
    detenerMotores();
    enPulsoBusqueda = false;
    tuvoObjetivoCerca = true;
    setEstado("FRENO_GARRA_CAPTURA");
    reportarTelemetria(true);
    ejecutarCapturaYRegistroEnSensor2(false);
    return;
  }

  if (distS1 > DISTANCIA_FRENO_GARRA_CM && distS1 <= UMBRAL_DETECCION_CM) {
    enPulsoBusqueda = false;
    if (distS1 <= 14) {
      tuvoObjetivoCerca = true;
    }
    detenerMotores();
    setEstado("ELEMENTO_DETECTADO_S1");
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
  avanzarConDeteccionPeriodica();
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
    ultimoChequeoAvanceMs = millis();
    setEstado("MODO_AUTONOMO");
    reportarTelemetria(true);
    logMsg(desdeJava ? F("JAVA_AUTONOMO_ON") : F("MODO_AUTONOMO_ON"));
  }
}

void procesarCaracter(char comando) {
  comando = toupper((unsigned char)comando);

  switch (comando) {
    case 'A':
      activarModoAutonomo(false);
      break;

    case 'M':
      modoAutonomo = false;
      modoEscape = false;
      contadorCapturasSeguras = 0;
      enPulsoBusqueda = false;
      tuvoObjetivoCerca = false;
      detenerMotores();
      posicionReposoBrazo();
      setEstado("MODO_MANUAL");
      reportarTelemetria(true);
      logMsg(F("MODO_MANUAL_ON"));
      break;

    case 'W':
      detenerMotores();
      clasificarElementoEnFrente(leerSensor1Navegacion());
      break;

    case 'T': {
      long dCaida = -1;
      bool ok = detectarCaidaEnSensor2(dCaida);
      if (ok) {
        enviarAmbos(F("PRUEBA_S2_CAIDA:"), dCaida);
      } else {
        logMsg(F("PRUEBA_S2_SIN_CAIDA"));
      }
      break;
    }

    case 'F': if (!modoAutonomo) { setEstado("AVANZAR_MAN"); avanzarRecto(); } break;
    case 'B': if (!modoAutonomo) { setEstado("RETROCEDER_MAN"); retrocederRecto(); } break;
    case 'L': if (!modoAutonomo) { setEstado("IZQUIERDA_MAN"); girarIzquierda(); } break;
    case 'R': if (!modoAutonomo) { setEstado("DERECHA_MAN"); girarDerecha(); } break;
    case 'S': detenerMotores(); setEstado("DETENIDO"); reportarTelemetria(true); break;

    case 'O': moverServoSuave(SERVO_QUINTO, GARRA_ABIERTA, 3, 15); break;
    case 'C': moverServoSuave(SERVO_QUINTO, GARRA_CERRADA, 3, 15); break;
    default: break;
  }
}

void procesarLineaComando(char* linea) {
  while (*linea == ' ' || *linea == '\t') linea++;
  int len = strlen(linea);
  while (len > 0 && (linea[len - 1] == ' ' || linea[len - 1] == '\t')) {
    linea[--len] = '\0';
  }
  if (len == 0) return;

  char upper[36];
  for (int i = 0; i < len && i < 35; i++) {
    upper[i] = toupper((unsigned char)linea[i]);
    upper[i + 1] = '\0';
  }

  if (strcmp_P(upper, PSTR("CMD:CAPTURAR_CANICA")) == 0) {
    ultimoComandoServidorMs = millis();
    if (!modoEscape) {
      ejecutarCapturaYRegistroEnSensor2(true);
    }
  } else if (strcmp_P(upper, PSTR("CMD:ESQUIVAR_PARED")) == 0) {
    ultimoComandoServidorMs = millis();
    esquivarParedMuchoDerecha();
  } else if (strcmp_P(upper, PSTR("CMD:APROXIMAR")) == 0) {
    ultimoComandoServidorMs = millis();
    if (modoEscape) {
      avanzarConDeteccionPeriodica();
    } else if (ultimaDistS1 > 0 && ultimaDistS1 < DISTANCIA_MIN_PINZA_CM) {
      retrocederPorPerdidaOEncima(F("APROX_MENOR_MIN"));
    } else {
      aproximarObjetivoLento();
    }
  } else if (strcmp_P(upper, PSTR("CMD:BUSCAR")) == 0) {
    ultimoComandoServidorMs = millis();
    if (modoEscape) {
      avanzarConDeteccionPeriodica();
    } else if (ultimaDistS1 <= 0 && tuvoObjetivoCerca) {
      retrocederPorPerdidaOEncima(F("BUSCAR_PERDIDA_CERCA"));
    } else {
      buscarConMovimiento();
    }
  } else if (strcmp_P(upper, PSTR("CMD:JAVA_AUTONOMO_ON")) == 0) {
    activarModoAutonomo(true);
  } else if (strcmp_P(upper, PSTR("CMD:JAVA_AUTONOMO_OFF")) == 0) {
    decisionExternaJava = false;
    modoAutonomo = false;
    enPulsoBusqueda = false;
    tuvoObjetivoCerca = false;
    detenerMotores();
    setEstado("MODO_MANUAL");
    reportarTelemetria(true);
    logMsg(F("JAVA_AUTONOMO_OFF"));
  } else if (len == 1) {
    procesarCaracter(linea[0]);
  }
}

void leerComandos() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (idxSerialJava > 0) {
        bufferSerialJava[idxSerialJava] = '\0';
        procesarLineaComando(bufferSerialJava);
        idxSerialJava = 0;
      }
    } else if (idxSerialJava < sizeof(bufferSerialJava) - 1) {
      bufferSerialJava[idxSerialJava++] = c;
    }
  }

  while (bluetooth.available() > 0) {
    char c = (char)bluetooth.read();
    if (c == '\n' || c == '\r') {
      if (idxBluetooth > 0) {
        bufferBluetooth[idxBluetooth] = '\0';
        procesarLineaComando(bufferBluetooth);
        idxBluetooth = 0;
      }
    } else if (idxBluetooth < sizeof(bufferBluetooth) - 1) {
      bufferBluetooth[idxBluetooth++] = c;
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

  setEstado("LISTO");
  reportarTelemetria(true);
  logMsg(F("ORQUITA_LISTO_SOLTAR_COSTADO"));
}

void loop() {
  leerComandos();

  if (modoAutonomo) {
    long dist = leerSensor1Navegacion();
    bool sinOrdenRecienteDeJava = !decisionExternaJava || (millis() - ultimoComandoServidorMs >= TIMEOUT_ORDEN_SERVIDOR_MS);
    bool enVentanaCriticaCaptura = (dist > 0 && dist <= DISTANCIA_FRENO_GARRA_CM) || (dist <= 0 && tuvoObjetivoCerca);

    if (sinOrdenRecienteDeJava || enVentanaCriticaCaptura) {
      ejecutarLogicaNavegacion(dist);
    }
  } else {
    reportarTelemetria(false);
  }

  delay(20);
}