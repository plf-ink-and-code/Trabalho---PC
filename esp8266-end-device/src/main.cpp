#include <Arduino.h>
#include <SoftwareSerial.h>
#include <DHT.h>

#define USE_HCSR04 1

#if USE_HCSR04
static const uint8_t PIN_TRIG = D1;
static const uint8_t PIN_ECHO = D2;
#endif
static const uint8_t PIN_DHT = D5;
static const uint8_t PIN_LINK_RX = D6;
static const uint8_t PIN_LINK_TX = D7;

static const unsigned long LINK_BAUD = 9600;
static const unsigned long PERIOD_MS = 2000;

SoftwareSerial link(PIN_LINK_RX, PIN_LINK_TX);
DHT dht(PIN_DHT, DHT11);

unsigned long lastRead = 0;

#if USE_HCSR04

float readDistanceCm(float tempC) {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);

  unsigned long us = pulseIn(PIN_ECHO, HIGH, 30000UL);
  if (us == 0) return NAN;

  float c = 331.3f + 0.606f * (isnan(tempC) ? 20.0f : tempC);
  return (us * c / 10000.0f) / 2.0f;
}
#endif

void appendField(String &line, bool &first, const char *key, float value, int decimals) {
  if (isnan(value)) return;
  if (!first) line += ",";
  line += "\"" + String(key) + "\":" + String(value, decimals);
  first = false;
}

void setup() {
  Serial.begin(115200);
  link.begin(LINK_BAUD);
#if USE_HCSR04
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
#endif
  dht.begin();
  Serial.println("\n[end-device] iniciado");
}

void loop() {
  if (millis() - lastRead < PERIOD_MS) return;
  lastRead = millis();

  float t = dht.readTemperature();
  float h = dht.readHumidity();

  String line = "{";
  bool first = true;
#if USE_HCSR04
  appendField(line, first, "d", readDistanceCm(t), 1);
#endif
  appendField(line, first, "t", t, 0);
  appendField(line, first, "h", h, 0);
  line += "}";

  link.println(line);
  Serial.println("[end-device] -> " + line);
}
