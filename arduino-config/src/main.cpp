#include <Arduino.h>
#include <SoftwareSerial.h>
#include "proto.h"

static const uint8_t PIN_RX = 8;
static const uint8_t PIN_TX = 9;
static const unsigned long BAUD = 9600;

SoftwareSerial radio(PIN_RX, PIN_TX);
static uint16_t localId = 0;

static void hex(const uint8_t *b, size_t n) {
  Serial.print(F("    <-"));
  for (size_t i = 0; i < n; i++) {
    Serial.print(' ');
    if (b[i] < 0x10) Serial.print('0');
    Serial.print(b[i], HEX);
  }
  Serial.println();
}

static bool xfer(uint8_t cmd, const uint8_t *p, size_t n, uint8_t *resp, size_t &rn) {
  uint8_t req[16];
  size_t qn = lm::build(req, localId, cmd, p, n);
  while (radio.available()) radio.read();
  delay(200);
  radio.write(req, qn);
  rn = 0;
  unsigned long end = millis() + 1500;
  while ((long)(end - millis()) > 0) {
    if (radio.available()) {
      uint8_t c = radio.read();
      if (rn < 40) resp[rn++] = c;
      end = millis() + 250;
    }
  }
  if (rn) hex(resp, rn);
  return lm::valid(resp, rn);
}

static void showAll() {
  uint8_t r[40];
  size_t rn;
  localId = 0;
  uint8_t z[3] = {0, 0, 0};
  if (!xfer(0xE2, z, 3, r, rn) || rn < 31 || r[2] != 0xE2) {
    Serial.println(F("[FALHA] leitura local (0xE2): sem resposta valida. Confira D8<-pino 3, D9->pino 2, GND, 5 V."));
    return;
  }
  localId = r[0] | (r[1] << 8);
  char buf[96];
  snprintf(buf, sizeof(buf), "[ok] ID=%u UID=%02X%02X%02X%02X fw=%u.%u canal=%u senha16=%u",
           localId, r[5], r[6], r[7], r[8], r[17], r[11], r[12], (unsigned)(r[3] | (r[4] << 8)));
  Serial.println(buf);

  uint8_t pc[3] = {0x00, 0xFF, 0xFF};
  if (xfer(0xC1, pc, 3, r, rn) && rn >= 9) {
    snprintf(buf, sizeof(buf), "[ok] classe=0x%02X (0=A, 2=C)", r[5]);
    Serial.println(buf);
  } else Serial.println(F("[FALHA] classe (0xC1)"));

  uint8_t pt[2] = {0x01, 0xFF};
  if (xfer(0xC1, pt, 2, r, rn) && rn >= 8) {
    snprintf(buf, sizeof(buf), "[ok] transparente=0x%02X (0xFF = desligado)", r[5]);
    Serial.println(buf);
  } else Serial.println(F("[FALHA] transparente (0xC1)"));

  uint8_t pl[3] = {0x00, 0x01, 0x00};
  if (xfer(0xD6, pl, 3, r, rn) && rn >= 10 && r[2] == 0xD6) {
    snprintf(buf, sizeof(buf), "[ok] potencia=%u dBm bw_idx=%u sf=%u cr_idx=%u", r[4], r[5], r[6], r[7]);
    Serial.println(buf);
  } else Serial.println(F("[FALHA] LoRa (0xD6)"));
}

void setup() {
  Serial.begin(115200);
  radio.begin(BAUD);
  delay(1500);
  Serial.println(F("\nLoRaMESH leitura (Uno). Comando: i = ler"));
  showAll();
}

void loop() {
  if (Serial.available() && Serial.read() == 'i') showAll();
}
