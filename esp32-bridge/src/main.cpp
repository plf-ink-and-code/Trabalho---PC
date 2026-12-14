#include <Arduino.h>

static const int RADIO_RX = 27;
static const int RADIO_TX = 26;
static const unsigned long BAUD = 9600;

void setup() {
  Serial.begin(BAUD);
  Serial2.begin(BAUD, SERIAL_8N1, RADIO_RX, RADIO_TX);
  pinMode(2, OUTPUT);
}

void loop() {
  while (Serial.available()) {
    Serial2.write(Serial.read());
    digitalWrite(2, HIGH);
  }
  while (Serial2.available()) {
    Serial.write(Serial2.read());
    digitalWrite(2, LOW);
  }
}
