#include <Arduino.h>
#include <SoftwareSerial.h>
#include <DHT.h>

#define USE_HCSR04 1

#if USE_HCSR04
static const uint8_t PIN_TRIG = 5;
static const uint8_t PIN_ECHO = 6;
#endif
static const uint8_t PIN_DHT = 4;
static const uint8_t PIN_LINK_RX = 8;
static const uint8_t PIN_LINK_TX = 9;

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

void appendField(char *line, size_t cap, bool &first, const char *key, float value, int decimals) {
  if (isnan(value)) return;
  char num[12];
  dtostrf(value, 1, decimals, num);
  size_t len = strlen(line);
  snprintf(line + len, cap - len, "%s\"%s\":%s", first ? "" : ",", key, num);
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
  Serial.println(F("\n[end-device] iniciado (Uno)"));
}

void loop() {
  if (millis() - lastRead < PERIOD_MS) return;
  lastRead = millis();

  float t = dht.readTemperature();
  float h = dht.readHumidity();

  char line[48] = "{";
  bool first = true;
#if USE_HCSR04
  appendField(line, sizeof(line), first, "d", readDistanceCm(t), 1);
#endif
  appendField(line, sizeof(line), first, "t", t, 0);
  appendField(line, sizeof(line), first, "h", h, 0);
  strncat(line, "}", sizeof(line) - strlen(line) - 1);

  link.println(line);
  Serial.print(F("[end-device] -> "));
  Serial.println(line);
}
