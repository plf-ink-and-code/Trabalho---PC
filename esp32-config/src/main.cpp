#include <Arduino.h>
#include "proto.h"

#if (LORA_PASSWORD + 0) == 0
#error "defina LORA_PASSWORD com 1 a 9 digitos, diferente de zero (make ... PASS=12345678)"
#endif
#ifndef ROLE_GATEWAY
#error "ROLE_GATEWAY nao definido: compile com -e gateway ou -e end_device"
#endif

static const uint32_t PASSWORD = LORA_PASSWORD;
#if ROLE_GATEWAY
static const uint16_t WANT_ID = 0;
#else
#ifndef END_DEVICE_ID
#define END_DEVICE_ID 1
#endif
static const uint16_t WANT_ID = END_DEVICE_ID;
#endif

static const int RADIO_RX = 27;
static const int RADIO_TX = 26;
static const uint8_t TRANSP_CMD = 0x10;
static const uint8_t CLASS_C = 0x02;
static const unsigned long BAUDS[] = {9600, 38400, 57600, 115200};

static uint16_t localId = 0;
static const unsigned long GAP_MS = 200;
static unsigned long lastTx = 0;

static void hex(const char *tag, const uint8_t *b, size_t n) {
  Serial.print(tag);
  for (size_t i = 0; i < n; i++) Serial.printf(" %02X", b[i]);
  Serial.println();
}

static bool xfer(uint8_t cmd, const uint8_t *p, size_t n, uint8_t *resp, size_t &rn) {
  uint8_t req[40];
  size_t qn = lm::build(req, localId, cmd, p, n);
  while (Serial2.available()) Serial2.read();

  while (millis() - lastTx < GAP_MS) delay(1);
  Serial2.write(req, qn);
  lastTx = millis();
  rn = 0;
  unsigned long end = millis() + 1500;
  while (millis() < end) {
    if (Serial2.available()) {
      if (rn < 64) resp[rn++] = Serial2.read();
      else Serial2.read();
      end = millis() + 250;
    }
  }
  if (rn) hex("    <-", resp, rn);
  return lm::valid(resp, rn);
}

static bool step(const char *name, bool ok) {
  Serial.printf("[%s] %s\n", ok ? "ok" : "FALHA", name);
  return ok;
}

struct Info {
  uint16_t id;
  uint16_t pw16;
  uint8_t uid[4], channel, baudIdx, fwVer, fwRev, mask;
};

static bool readInfo(Info &i) {
  uint8_t z[3] = {0, 0, 0}, r[64];
  size_t rn;
  if (!xfer(0xE2, z, 3, r, rn) || rn < 31 || r[2] != 0xE2) return false;
  i.id = r[0] | (r[1] << 8);
  i.pw16 = r[3] | (r[4] << 8);
  memcpy(i.uid, r + 5, 4);
  i.fwRev = r[11];
  i.channel = r[12];
  i.baudIdx = r[16];
  i.fwVer = r[17];
  i.mask = r[27];
  localId = i.id;
  return true;
}

static void printInfo(const Info &i) {
  Serial.printf("    ID=%u UID=%02X%02X%02X%02X fw=%u.%u canal=%u baud_idx=%u mascara=0x%02X senha16=%u (esperada %u)\n",
                i.id, i.uid[0], i.uid[1], i.uid[2], i.uid[3], i.fwVer, i.fwRev, i.channel, i.baudIdx, i.mask, i.pw16,
                (unsigned)(PASSWORD & 0xFFFF));
}

static bool findRadio(Info &i) {
  for (unsigned long b : BAUDS) {
    Serial2.end();
    Serial2.begin(b, SERIAL_8N1, RADIO_RX, RADIO_TX);
    delay(50);
    Serial.printf("tentando %lu baud...\n", b);
    localId = 0;
    if (readInfo(i)) {
      Serial.printf("radio respondeu a %lu baud\n", b);
      return true;
    }
  }
  return false;
}

static bool readClass(uint8_t &cls) {
  uint8_t p[3] = {0x00, 0xFF, 0xFF}, r[64];
  size_t rn;
  if (!xfer(0xC1, p, 3, r, rn) || rn < 9) return false;
  cls = r[5];
  return true;
}

static bool readTransp(uint8_t &code) {
  uint8_t p[2] = {0x01, 0xFF}, r[64];
  size_t rn;
  if (!xfer(0xC1, p, 2, r, rn) || rn < 8) return false;
  code = r[5];
  return true;
}

static bool readLora(uint8_t out[4]) {
  uint8_t p[3] = {0x00, 0x01, 0x00}, r[64];
  size_t rn;
  if (!xfer(0xD6, p, 3, r, rn) || rn < 10 || r[2] != 0xD6) return false;
  memcpy(out, r + 4, 4);
  return true;
}

static void showLora() {
  uint8_t l[4];
  if (step("LoRa (0xD6)", readLora(l)))
    Serial.printf("    potencia=%u dBm bw_idx=%u (0=125k 1=250k 2=500k) sf=%u cr_idx=%u (1=4/5)\n", l[0], l[1], l[2], l[3]);
}

static void showAll() {
  Info i;
  if (!step("leitura local (0xE2)", findRadio(i))) return;
  printInfo(i);
  uint8_t v;
  if (step("classe (0xC1)", readClass(v))) Serial.printf("    classe=0x%02X (0=A, 2=C)\n", v);
  if (step("transparente (0xC1)", readTransp(v))) Serial.printf("    codigo=0x%02X (0xFF = desligado)\n", v);
  showLora();
}

static void configure() {
  Serial.printf("=== configurando como %s (ID %u) ===\n", ROLE_GATEWAY ? "GATEWAY" : "END DEVICE", WANT_ID);
  Info i;
  if (!step("leitura local (0xE2)", findRadio(i))) return;
  printInfo(i);
  uint8_t r[64];
  size_t rn;

  if (i.id != WANT_ID) {

    uint8_t p[10] = {0, 0, i.uid[0], i.uid[1], i.uid[2], i.uid[3], i.mask, 0, 0, i.baudIdx};
    localId = WANT_ID;
    xfer(0xCA, p, sizeof p, r, rn);
    Info j;
    if (!step("ID gravado (confirmado por nova leitura)", readInfo(j) && j.id == WANT_ID)) {
      Serial.println("    o radio nao aceitou o ID. Pare aqui e mande a saida acima.");
      return;
    }
  }
  localId = WANT_ID;

  uint8_t pw[5] = {0x04, (uint8_t)PASSWORD, (uint8_t)(PASSWORD >> 8), (uint8_t)(PASSWORD >> 16), (uint8_t)(PASSWORD >> 24)};
  step("senha (0xCD)", xfer(0xCD, pw, 5, r, rn) && rn >= 7 && r[2] == 0xCD);

#if !ROLE_GATEWAY
  {
    uint8_t p[3] = {0x00, CLASS_C, 0x00};
    xfer(0xC1, p, 3, r, rn);
    uint8_t c = 0xFF;
    step("classe C", readClass(c) && c == CLASS_C);
  }
#endif
  {
    uint8_t p[2] = {0x01, TRANSP_CMD};
    xfer(0xC1, p, 2, r, rn);
    uint8_t t = 0xFF;
    step("interface transparente", readTransp(t) && t == TRANSP_CMD);
  }
#if defined(LORA_SF) || defined(LORA_BW) || defined(LORA_CR)
  {
    uint8_t l[4];
    if (readLora(l)) {
#ifdef LORA_BW
      l[1] = LORA_BW;
#endif
#ifdef LORA_SF
      l[2] = LORA_SF;
#endif
#ifdef LORA_CR
      l[3] = LORA_CR;
#endif
      uint8_t p[5] = {0x01, l[0], l[1], l[2], l[3]};
      xfer(0xD6, p, 5, r, rn);
    }
  }
#endif
  showLora();
  Serial.println("Anote SF/BW/CR: precisam ser iguais nos dois radios. Depois desligue e ligue o radio e use 'i' para ver se persistiu.");
  Serial.println("=== fim ===");
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\nLoRaMESH config. Comandos: i = ler, c = configurar, l = ler LoRa");
  showAll();
}

void loop() {
  if (!Serial.available()) return;
  char c = Serial.read();
  if (c == 'i') showAll();
  else if (c == 'c') configure();
  else if (c == 'l') showLora();
}
