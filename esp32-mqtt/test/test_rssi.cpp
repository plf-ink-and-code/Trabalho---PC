#include <cstdio>
#include <cstring>
#include "proto.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FALHOU: %s (linha %d)\n", #c, __LINE__); fails++; } } while (0)

static void makeResp(uint8_t *b, uint16_t id, uint16_t gw, uint8_t rf, uint8_t rr, int8_t sf, int8_t sr) {
  uint8_t p[8] = {(uint8_t)gw, (uint8_t)(gw >> 8), rf, rr, (uint8_t)sf, (uint8_t)sr, 0, 0};
  size_t n = lm::build(b, id, 0xD5, p, sizeof p);
  CHECK(n == lm::RSSI_RESP_LEN);
}

int main() {

  uint8_t pwd[] = {0x04, 0x4E, 0x61, 0xBC, 0x00}, f[32];
  size_t n = lm::build(f, 6, 0xCD, pwd, sizeof pwd);
  CHECK(n == 10 && f[8] == 0x4E && f[9] == 0xA1);

  uint8_t q[16];
  n = lm::buildRssiReq(q, 1);
  CHECK(n == 10);
  const uint8_t head[] = {0x01, 0x00, 0xD5, 0x01, 0x02, 0x00, 0x00, 0x00};
  CHECK(memcmp(q, head, sizeof head) == 0);
  CHECK(lm::valid(q, n));

  uint8_t b[13];
  makeResp(b, 1, 0, 0x2D, 0x30, 9, -5);
  lm::Rssi r{};
  CHECK(lm::parseRssiResp(b, 1, r));
  CHECK(r.gw == 0 && r.rssiFwd == -45 && r.rssiRet == -48 && r.snrFwd == 9 && r.snrRet == -5);

  makeResp(b, 1, 0, 0x80, 0x80, 0, 0);
  CHECK(lm::parseRssiResp(b, 1, r) && r.rssiFwd == -128 && r.rssiRet == -128);

  makeResp(b, 1, 0, 0x2D, 0x30, 9, -5);
  b[12] ^= 0xFF;
  CHECK(!lm::parseRssiResp(b, 1, r));
  makeResp(b, 1, 0, 0x2D, 0x30, 9, -5);
  CHECK(!lm::parseRssiResp(b, 2, r));
  uint8_t d6[13];
  uint8_t p[8] = {0};
  lm::build(d6, 1, 0xD6, p, sizeof p);
  CHECK(!lm::parseRssiResp(d6, 1, r));

  const char *junk = "\x01\x00{\"d\":57.6,\"t\":24,\"h\":52}\r\n";
  makeResp(b, 1, 0, 0x2D, 0x30, 9, -5);
  lm::RssiScanner s;
  bool found = false;
  for (const char *c = junk; *c; c++) CHECK(!s.push((uint8_t)*c, 1, r));
  for (size_t i = 0; i < 13; i++) found = s.push(b[i], 1, r) || found;
  CHECK(found && r.rssiRet == -48);

  s.reset();
  found = false;
  for (int k = 0; k < 5; k++)
    for (const char *c = junk; *c; c++) found = s.push((uint8_t)*c, 1, r) || found;
  CHECK(!found);

  s.reset();
  found = false;
  for (size_t i = 0; i < 12; i++) found = s.push(b[i], 1, r) || found;
  CHECK(!found);

  printf(fails ? "%d falha(s)\n" : "OK: todos os testes passaram\n", fails);
  return fails != 0;
}
