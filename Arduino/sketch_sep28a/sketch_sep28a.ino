
#include <SoftwareSerial.h>

SoftwareSerial bluetooth(2, 3); // RX, TX

const int TRIG_PIN = 9;
const int ECHO_PIN = 10;

const float DISTANCIA_MINIMA = 3.0;
const float DISTANCIA_MAXIMA = 20.0;

bool modoAutonomo = false;
bool objetoPresente = false;

unsigned long ultimaMedicion = 0;

float medirDistancia() {

  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(5);

  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);

  digitalWrite(TRIG_PIN, LOW);

  unsigned long duracion = pulseIn(ECHO_PIN, HIGH, 40000UL);

  if (duracion == 0) {
    return -1;
  }

  return duracion * 0.0343 / 2.0;
}

void recibirComandos() {

    while (bluetooth.available() > 0) {

        char comando = bluetooth.read();

        Serial.print("CARACTER RECIBIDO: ");
        Serial.println((int)comando);

        if (comando == '\n' || comando == '\r') {
            continue;
        }

        if (comando == 'A' || comando == 'a') {

            modoAutonomo = true;
            objetoPresente = false;

            Serial.println("COMANDO A DETECTADO");
            Serial.println("MODO AUTONOMO ACTIVADO");

            bluetooth.println("MODO_AUTONOMO:ACTIVADO");

        } else if (comando == 'M' || comando == 'm') {

            modoAutonomo = false;
            objetoPresente = false;

            Serial.println("MODO AUTONOMO DESACTIVADO");

            bluetooth.println("MODO_AUTONOMO:DESACTIVADO");
        }

        Serial.print("ESTADO ACTUAL: ");
        Serial.println(modoAutonomo);
    }
}

void setup() {

  Serial.begin(9600);
  bluetooth.begin(9600);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  digitalWrite(TRIG_PIN, LOW);

  Serial.println("FOXLIFT INICIADO");

  bluetooth.println("FOX LIFT LISTO");
  bluetooth.println("MODO_AUTONOMO:DESACTIVADO");
}

void loop() {
    recibirComandos();

    if (!modoAutonomo) {
        return;
    }

    if (millis() - ultimaMedicion < 200) {
        return;
    }

    ultimaMedicion = millis();

    float distancia = medirDistancia();

    Serial.print("MODO AUTONOMO ACTIVO | Distancia: ");
    Serial.print(distancia);
    Serial.println(" cm");

    if (distancia < 0) {
        Serial.println("ERROR: No se pudo medir");
        objetoPresente = false;
        return;
    }

    bool detectado = distancia >= DISTANCIA_MINIMA && distancia <= DISTANCIA_MAXIMA;

    if (detectado && !objetoPresente) {
        Serial.println("OBJETO DETECTADO");

        bluetooth.print("OBJETO:");
        bluetooth.println(distancia, 2);

        Serial.println("OBJETO ENVIADO A JAVA");
    }

    objetoPresente = detectado;
}
