/*
 * PROYECTO: Orquita - Cliente Robótico (Bahía de Caza)
 * PLACA: Arduino UNO
 *
 * MAPA DE PINES:
 * - L298N (Izq):   ENA -> ~3, IN1 -> 5,  IN2 -> 6
 * - L298N (Der):   ENB -> ~9, IN3 -> A0, IN4 -> A1
 * - HC-05:         TXD -> 10 (RX), RXD -> 11 (TX), STATE -> 4 (opcional)
 * - Ultrasonido 1: TRIG -> 7, ECHO -> 8
 * - Ultrasonido 2: TRIG -> 12, ECHO -> 13
 * - PCA9685:       SDA -> A4, SCL -> A5, OE -> 2 (opcional), Canales 0..4 (5 servos)
 */

#include <SoftwareSerial.h>
#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

// --- 1. COMUNICACIÓN BLUETOOTH (HC-05 en pines 10 y 11) ---
const int PIN_BT_RX = 10; // Recibe desde HC-05 TXD
const int PIN_BT_TX = 11; // Envía hacia HC-05 RXD
const int PIN_BT_STATE = 4; // Opcional: estado de enlace Bluetooth
SoftwareSerial bluetooth(PIN_BT_RX, PIN_BT_TX);

// --- 2. SERVOMOTORES (PCA9685 por I2C en A4/A5) ---
Adafruit_PWMServoDriver pca = Adafruit_PWMServoDriver(0x40);
const int PIN_PCA_OE = 2; // Opcional: LOW habilita PWM, HIGH deshabilita
#define SERVOMIN  150
#define SERVOMAX  600

const int SERVO_BASE   = 0;
const int SERVO_HOMBRO = 1;
const int SERVO_CODO   = 2;
const int SERVO_MUNECA = 3;
const int SERVO_PINZA  = 4;

// --- 3. MOTORES DC (Driver L298N) ---
const int ENA = 3;  // PWM izquierdo
const int IN1 = 5;
const int IN2 = 6;

const int ENB = 9;  // PWM derecho
const int IN3 = A0;
const int IN4 = A1;

// --- 4. SENSORES DE ULTRASONIDO ---
const int TRIG_SENSOR_1 = 7;
const int ECHO_SENSOR_1 = 8;

const int TRIG_SENSOR_2 = 12;
const int ECHO_SENSOR_2 = 13;

// --- 5. VARIABLES DE CONTROL ---
bool modoAutonomo = false;
unsigned long tiempoEscaneo = 0;
bool girandoEnEscaneo = false;

void setup() {
  pinMode(PIN_BT_STATE, INPUT);
  pinMode(PIN_PCA_OE, OUTPUT);
  digitalWrite(PIN_PCA_OE, LOW); // Habilita salidas PWM del PCA9685

  pinMode(ENA, OUTPUT);
  pinMode(IN1, OUTPUT); pinMode(IN2, OUTPUT);
  pinMode(ENB, OUTPUT);
  pinMode(IN3, OUTPUT); pinMode(IN4, OUTPUT);

  pinMode(TRIG_SENSOR_1, OUTPUT); pinMode(ECHO_SENSOR_1, INPUT);
  pinMode(TRIG_SENSOR_2, OUTPUT); pinMode(ECHO_SENSOR_2, INPUT);

  bluetooth.begin(9600);

  pca.begin();
  pca.setPWMFreq(50);

  posicionReposo();
  detenerMotores();

  bluetooth.println("ORQUITA_CLIENTE_LISTO");
}

void loop() {
  // Si se pierde el estado del HC-05 (si usás el pin STATE), detiene el robot por seguridad
  // Descomentá estas líneas solo si conectaste STATE al pin 4:
  // if (digitalRead(PIN_BT_STATE) == LOW) {
  //   modoAutonomo = false;
  //   detenerMotores();
  // }

  leerBluetooth();

  if (modoAutonomo) {
    long dist1 = obtenerDistancia(TRIG_SENSOR_1, ECHO_SENSOR_1);
    delay(30); // Reduce interferencia acústica entre ambos sensores
    long dist2 = obtenerDistancia(TRIG_SENSOR_2, ECHO_SENSOR_2);

    ejecutarLogicaNavegacion(dist1, dist2);
  }
}

void leerBluetooth() {
  if (bluetooth.available()) {
    char comando = bluetooth.read();

    switch (comando) {
      case 'A':
        modoAutonomo = true;
        girandoEnEscaneo = false;
        bluetooth.println("MODO_AUTONOMO_ON");
        break;

      case 'M':
        modoAutonomo = false;
        detenerMotores();
        bluetooth.println("MODO_MANUAL_ON");
        break;

      case 'F': if (!modoAutonomo) avanzar(); break;
      case 'B': if (!modoAutonomo) retroceder(); break;
      case 'L': if (!modoAutonomo) girarIzquierda(); break;
      case 'R': if (!modoAutonomo) girarDerecha(); break;
      case 'S': detenerMotores(); break;

      case 'O': moverServo(SERVO_PINZA, 0); break;
      case 'C': moverServo(SERVO_PINZA, 85); break;
    }
  }
}

void ejecutarLogicaNavegacion(long dist1, long dist2) {
  // Evasión de obstáculo cercano en Sensor 1
  if (dist1 > 0 && dist1 <= 20) {
    girandoEnEscaneo = false;
    bluetooth.println("EVADIENDO_OBSTACULO");
    retroceder();
    delay(250);
    girarIzquierda();
    delay(350);
    detenerMotores();
    return;
  }

  // Detección cercana en Sensor 2 (ajustá el umbral según tu diseño)
  if (dist2 > 0 && dist2 <= 6) {
    detenerMotores();
    bluetooth.println("OBJETIVO_CERCANO");
    rutinaCaptura();
    bluetooth.println("CAPTURA_ENVIADA");
    modoAutonomo = false;
    return;
  }

  // Aproximación si el Sensor 2 detecta objetivo en rango medio
  if (dist2 > 6 && dist2 <= 35) {
    girandoEnEscaneo = false;
    avanzar();
  }
  // Búsqueda en pulsos cortos
  else {
    unsigned long ahora = millis();
    if (!girandoEnEscaneo && (ahora - tiempoEscaneo >= 150)) {
      tiempoEscaneo = ahora;
      girandoEnEscaneo = true;
      girarDerecha();
    } else if (girandoEnEscaneo && (ahora - tiempoEscaneo >= 80)) {
      tiempoEscaneo = ahora;
      girandoEnEscaneo = false;
      detenerMotores();
    }
  }
}

void rutinaCaptura() {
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
}

void posicionReposo() {
  moverServo(SERVO_BASE, 90);
  moverServo(SERVO_HOMBRO, 45);
  moverServo(SERVO_CODO, 120);
  moverServo(SERVO_MUNECA, 90);
  moverServo(SERVO_PINZA, 0);
}

void avanzar() {
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
  analogWrite(ENA, 220);
  analogWrite(ENB, 220);
}

void retroceder() {
  digitalWrite(IN1, LOW);  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, LOW);  digitalWrite(IN4, HIGH);
  analogWrite(ENA, 220);
  analogWrite(ENB, 220);
}

void girarIzquierda() {
  digitalWrite(IN1, LOW);  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
  analogWrite(ENA, 200);
  analogWrite(ENB, 200);
}

void girarDerecha() {
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);  digitalWrite(IN4, HIGH);
  analogWrite(ENA, 200);
  analogWrite(ENB, 200);
}

void detenerMotores() {
  digitalWrite(IN1, LOW); digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW); digitalWrite(IN4, LOW);
  analogWrite(ENA, 0);
  analogWrite(ENB, 0);
}

void moverServo(int canal, int grados) {
  grados = constrain(grados, 0, 180);
  int pulso = map(grados, 0, 180, SERVOMIN, SERVOMAX);
  pca.setPWM(canal, 0, pulso);
}

long obtenerDistancia(int pinTrig, int pinEcho) {
  digitalWrite(pinTrig, LOW);  delayMicroseconds(2);
  digitalWrite(pinTrig, HIGH); delayMicroseconds(10);
  digitalWrite(pinTrig, LOW);

  long duracion = pulseIn(pinEcho, HIGH, 25000);
  if (duracion == 0) return 0;
  return duracion * 0.034 / 2;
}