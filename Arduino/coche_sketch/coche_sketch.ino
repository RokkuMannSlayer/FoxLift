/*
 * PROYECTO: Robot Recolector de Canicas con Evasión de Obstáculos
 * PLACA: Arduino Uno (Cableado exacto de pines 0 al 11 + A4/A5)
 * 
 * MAPA DE CONEXIONES:
 * - Driver L298N:         ENA->0, IN1->1, IN2->2, IN3->3, IN4->4, ENB->5
 * - Bluetooth HC-05:      Pin 6 (a TXD), Pin 7 (a RXD)
 * - Ultrasonido Superior: Trig->8, Echo->9   (Detecta paredes y obstáculos altos)
 * - Ultrasonido Inferior: Trig->10, Echo->11 (Detecta canicas al ras del suelo)
 * - PCA9685 (5 Servos):   SDA->A4, SCL->A5   (Canales 0 al 4)
 * 
 * IMPORTANTE: Desconectar cables de pines 0 y 1 solo mientras se sube el código por USB.
 */

#include <SoftwareSerial.h>
#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

// --- 1. COMUNICACIÓN BLUETOOTH (Pines 6 y 7) ---
SoftwareSerial bluetooth(6, 7);

// --- 2. BRAZO ROBÓTICO (PCA9685 en A4 y A5) ---
Adafruit_PWMServoDriver pca = Adafruit_PWMServoDriver();
#define SERVOMIN  150 // Pulso mínimo (0 grados)
#define SERVOMAX  600 // Pulso máximo (180 grados)

const int SERVO_BASE    = 0; // Canal 0 - Base
const int SERVO_HOMBRO  = 1; // Canal 1 - Hombro
const int SERVO_CODO    = 2; // Canal 2 - Codo
const int SERVO_MUNECA  = 3; // Canal 3 - Muñeca
const int SERVO_PINZA   = 4; // Canal 4 - Pinza para canicas

// --- 3. MOTORES DE TRACCIÓN (DRIVER L298N en Pines 0 al 5) ---
const int ENA = 0; // Motor Izquierdo
const int IN1 = 1;
const int IN2 = 2;
const int IN3 = 3; // Motor Derecho
const int IN4 = 4;
const int ENB = 5;

// --- 4. SENSORES DE ULTRASONIDO ---
const int TRIG_OBSTACULO = 8;  // Sensor alto (paredes/cajas)
const int ECHO_OBSTACULO = 9;
const int TRIG_CANICA    = 10; // Sensor bajo (al ras del suelo para canicas)
const int ECHO_CANICA    = 11;

// --- 5. VARIABLES DE CONTROL ---
bool modoAutonomo = false;
unsigned long tiempoEscaneo = 0;
bool girandoEnEscaneo = false;

void setup() {
  bluetooth.begin(9600);   
  
  pinMode(ENA, OUTPUT);
  pinMode(IN1, OUTPUT); pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT); pinMode(IN4, OUTPUT);
  pinMode(ENB, OUTPUT);
  
  pinMode(TRIG_OBSTACULO, OUTPUT); pinMode(ECHO_OBSTACULO, INPUT);
  pinMode(TRIG_CANICA, OUTPUT);    pinMode(ECHO_CANICA, INPUT);
  
  pca.begin();
  pca.setPWMFreq(50); // Frecuencia estándar 50 Hz
  
  posicionReposo();
  detenerMotores();

  bluetooth.println("--- Recolector de Canicas Listo ---");
}

void loop() {
  // 1. Revisar comandos Bluetooth (Prioridad máxima)
  leerBluetooth();

  // 2. Lógica autónoma
  if (modoAutonomo) {
    long distObstaculo = obtenerDistancia(TRIG_OBSTACULO, ECHO_OBSTACULO);
    delay(30); // Evita cruce de ecos entre ambos sensores
    long distCanica = obtenerDistancia(TRIG_CANICA, ECHO_CANICA);

    ejecutarLogicaCanicas(distObstaculo, distCanica);
  }
}

// --- CONTROL BLUETOOTH ---
void leerBluetooth() {
  if (bluetooth.available()) {
    char comando = bluetooth.read();
    
    switch (comando) {
      case 'A': // Activar búsqueda autónoma de canicas
        modoAutonomo = true;
        girandoEnEscaneo = false;
        bluetooth.println("BUSQUEDA_CANICAS_ON");
        break;

      case 'M': // Parada de emergencia y vuelta a modo manual
        modoAutonomo = false;
        detenerMotores();
        bluetooth.println("MODO_MANUAL_ON");
        break;
        
      // Control manual
      case 'F': if (!modoAutonomo) avanzar(); break;
      case 'B': if (!modoAutonomo) retroceder(); break;
      case 'L': if (!modoAutonomo) girarIzquierda(); break;
      case 'R': if (!modoAutonomo) girarDerecha(); break;
      case 'S': detenerMotores(); break;

      // Pinza manual
      case 'O': moverServo(SERVO_PINZA, 0);  break;
      case 'C': moverServo(SERVO_PINZA, 85); break;
    }
  }
}

// --- LÓGICA DIFERENCIAL: OBSTÁCULOS VS. CANICAS ---
void ejecutarLogicaCanicas(long obstaculo, long canica) {
  
  // 1. PRIORIDAD: EVASIÓN DE OBSTÁCULOS ALTOS (Sensor superior <= 20 cm)
  if (obstaculo > 0 && obstaculo <= 20) {
    girandoEnEscaneo = false;
    bluetooth.println("OBSTACULO_EVADIENDO");
    retroceder();
    delay(250);
    girarIzquierda(); // Esquiva hacia un lado
    delay(350);
    detenerMotores();
    return;
  }

  // 2. AGARRE DE CANICA: Sensor inferior detecta algo a <= 6 cm (y arriba está libre)
  if (canica > 0 && canica <= 6) {
    detenerMotores();
    bluetooth.println("CANICA_ENCONTRADA_AGARRANDO"); 
    
    rutinaAgarreCanica();

    bluetooth.println("CANICA_GUARDADA");
    modoAutonomo = false; // Cambia a manual tras guardar (borra esta línea si quieres que siga buscando)
    return;
  }

  // 3. APROXIMACIÓN A LA CANICA: Sensor inferior la ve entre 7 y 35 cm
  if (canica > 6 && canica <= 35) {
    girandoEnEscaneo = false;
    avanzar();
  } 
  // 4. BÚSQUEDA: No ve canicas ni obstáculos cerca -> Gira en pulsos cortos
  else {
    unsigned long ahora = millis();
    if (!girandoEnEscaneo && (ahora - tiempoEscaneo >= 150)) {
      tiempoEscaneo = ahora;
      girandoEnEscaneo = true;
      girarDerecha();
    } 
    else if (girandoEnEscaneo && (ahora - tiempoEscaneo >= 80)) {
      tiempoEscaneo = ahora;
      girandoEnEscaneo = false;
      detenerMotores();
    }
  }
}

// --- SECUENCIA DEL BRAZO PARA RECOGER LA CANICA ---
void rutinaAgarreCanica() {
  moverServo(SERVO_PINZA, 0);     // Abre pinza
  moverServo(SERVO_BASE, 90);     // Centra base
  delay(500);

  // Baja hacia el suelo donde está la canica
  moverServo(SERVO_CODO, 150);
  moverServo(SERVO_HOMBRO, 125);  // Ajustar este ángulo según altura de la canica
  moverServo(SERVO_MUNECA, 120);
  delay(800);

  // Cierra pinza para sujetar la canica (ajustar ángulo según diámetro de la canica)
  moverServo(SERVO_PINZA, 90);
  delay(600);

  // Levanta la canica
  moverServo(SERVO_HOMBRO, 45);
  delay(500);
  moverServo(SERVO_CODO, 90);
  moverServo(SERVO_MUNECA, 90);
  delay(600);

  // Gira hacia el depósito trasero y suelta
  moverServo(SERVO_BASE, 180);
  delay(800);
  moverServo(SERVO_PINZA, 0);
  delay(500);

  // Vuelve a posición inicial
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

// --- FUNCIONES DE MOTORES (PINES 0 AL 5) ---
void avanzar() {
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
  digitalWrite(ENA, HIGH);
  analogWrite(ENB, 255);
}

void retroceder() {
  digitalWrite(IN1, LOW);  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, LOW);  digitalWrite(IN4, HIGH);
  digitalWrite(ENA, HIGH);
  analogWrite(ENB, 255);
}

void girarIzquierda() {
  digitalWrite(IN1, LOW);  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
  digitalWrite(ENA, HIGH);
  analogWrite(ENB, 255);
}

void girarDerecha() {
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);  digitalWrite(IN4, HIGH);
  digitalWrite(ENA, HIGH);
  analogWrite(ENB, 255);
}

void detenerMotores() {
  digitalWrite(IN1, LOW); digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW); digitalWrite(IN4, LOW);
  digitalWrite(ENA, LOW);
  analogWrite(ENB, 0);
}

// --- FUNCIONES AUXILIARES ---
void moverServo(int canal, int grados) {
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
