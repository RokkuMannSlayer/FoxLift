#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

// --- PCA9685 por I2C (A4 / A5) ---
Adafruit_PWMServoDriver pca = Adafruit_PWMServoDriver(0x40);
const int PIN_PCA_OE = 2; // LOW habilita PWM, HIGH deshabilita
#define SERVOMIN 150
#define SERVOMAX 600

// Canales en la PCA9685
const int SERVO_BASE      = 0;
const int SERVO_ESLABON_1 = 1;
const int SERVO_ESLABON_2 = 3;
const int SERVO_ESLABON_3 = 4;
const int SERVO_QUINTO    = 12; // Garra / pinza

// Posicion de reposo
const int BASE_REPOSO       = 85;
const int ESLABON1_REPOSO   = 110;
const int ESLABON2_REPOSO   = 140;
const int ESLABON3_REPOSO   = 130;
const int GARRA_ABIERTA     = 180;
const int GARRA_CERRADA     = 150;

// Postura de captura (Eslabon 1 a 90, Eslabon 2 y 3 en su postura)
const int ESLABON1_ATRAPAR  = 45;
const int ESLABON2_ATRAPAR  = 145;
const int ESLABON3_ATRAPAR  = 90;

// Postura sobre Sensor 2 para soltar
const int BASE_SOLTAR_S2     = 90;
const int ESLABON1_SOLTAR_S2 = 100;
const int ESLABON2_SOLTAR_S2 = 95;
const int ESLABON3_SOLTAR_S2 = 85;

int anguloActualServo[16];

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

void moverServoLento(int canal, int destino) {
  moverServoSuave(canal, destino, 2, 22);
}

void posicionReposo() {
  Serial.println("-> Yendo a posicion de reposo...");
  moverServoSuave(SERVO_BASE, BASE_REPOSO);
  moverServoSuave(SERVO_ESLABON_1, ESLABON1_REPOSO);
  moverServoSuave(SERVO_ESLABON_2, ESLABON2_REPOSO);
  moverServoSuave(SERVO_ESLABON_3, ESLABON3_REPOSO);
  moverServoSuave(SERVO_QUINTO, GARRA_ABIERTA);
  Serial.println("-> Reposo listo.");
}

void ejecutarMovimientoCaptura() {
  Serial.println("=== INICIANDO MOVIMIENTO DE CAPTURA ===");

  // 1. Abrir garra y bajar eslabones lento
  Serial.println("1/4 Abriendo garra y bajando eslabones lento...");
  moverServoLento(SERVO_QUINTO, GARRA_ABIERTA);
  moverServoLento(SERVO_ESLABON_1, ESLABON1_ATRAPAR);
  moverServoLento(SERVO_ESLABON_2, ESLABON2_ATRAPAR);
  moverServoLento(SERVO_ESLABON_3, ESLABON3_ATRAPAR);
  delay(250);

  // 2. Cerrar garra sobre la canica
  Serial.println("2/4 Cerrando garra...");
  moverServoLento(SERVO_QUINTO, GARRA_CERRADA);
  delay(450);

  // 3. Llevar sobre Sensor 2 y abrir garra para soltar
  Serial.println("3/4 Llevando hacia Sensor 2 y soltando...");
  moverServoSuave(SERVO_BASE, BASE_SOLTAR_S2);
  moverServoSuave(SERVO_ESLABON_1, ESLABON1_SOLTAR_S2);
  moverServoSuave(SERVO_ESLABON_2, ESLABON2_SOLTAR_S2);
  moverServoSuave(SERVO_ESLABON_3, ESLABON3_SOLTAR_S2);
  delay(250);
  moverServoSuave(SERVO_QUINTO, GARRA_ABIERTA);
  delay(350);

  // 4. Volver a reposo
  Serial.println("4/4 Volviendo a reposo...");
  posicionReposo();
  Serial.println("=== CAPTURA FINALIZADA ===");
}

void setup() {
  pinMode(PIN_PCA_OE, OUTPUT);
  digitalWrite(PIN_PCA_OE, LOW);

  Serial.begin(9600);
  while (!Serial) {
    ;
  }

  for (int i = 0; i < 16; i++) {
    anguloActualServo[i] = 90;
  }

  pca.begin();
  pca.setPWMFreq(50);

  posicionReposo();

  Serial.println("Listo. Presiona 'A' para ejecutar captura.");
  Serial.println("Opcional: 'R' reposo | 'O' abrir garra | 'C' cerrar garra.");
}

void loop() {
  if (Serial.available() > 0) {
    char tecla = toupper((char)Serial.read());
    if (tecla == '\n' || tecla == '\r' || tecla == ' ') return;

    if (tecla == 'A') {
      ejecutarMovimientoCaptura();
    } else if (tecla == 'R') {
      posicionReposo();
    } else if (tecla == 'O') {
      moverServoSuave(SERVO_QUINTO, GARRA_ABIERTA);
      Serial.println("Garra abierta.");
    } else if (tecla == 'C') {
      moverServoSuave(SERVO_QUINTO, GARRA_CERRADA);
      Serial.println("Garra cerrada.");
    }
  }
}