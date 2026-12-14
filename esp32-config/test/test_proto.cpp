#include <cstdio>
#include <cstring>
#include "proto.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FALHOU: %s (linha %d)\n", #c, __LINE__); fails++; } } while (0)

int main() {

  uint8_t pwd[] = {0x04, 0x4E, 0x61, 0xBC, 0x00};
  uint8_t f[32];
  size_t n = lm::build(f, 6, 0xCD, pwd, sizeof pwd);
  const uint8_t want[] = {0x06, 0x00, 0xCD, 0x04, 0x4E, 0x61, 0xBC, 0x00, 0x4E, 0xA1};
  CHECK(n == sizeof want);
  CHECK(memcmp(f, want, n) == 0);
  CHECK(lm::valid(f, n));

  f[3] ^= 1;
  CHECK(!lm::valid(f, n));
  CHECK(!lm::valid(f, 4));

  uint8_t z[3] = {0, 0, 0};
  n = lm::build(f, 0, 0xE2, z, 3);
  CHECK(n == 8 && f[2] == 0xE2 && lm::valid(f, n));

  printf(fails ? "%d falha(s)\n" : "ok\n", fails);
  return fails != 0;
}
