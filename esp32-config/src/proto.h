#pragma once
#include <stddef.h>
#include <stdint.h>

namespace lm {

inline uint16_t crc16(const uint8_t *d, size_t n) {
  uint16_t c = 0xC181;
  for (size_t i = 0; i < n; i++) {
    c ^= d[i];
    for (int j = 0; j < 8; j++) {
      uint16_t lsb = c & 1;
      c >>= 1;
      if (lsb) c ^= 0xA001;
    }
  }
  return c;
}

inline size_t build(uint8_t *out, uint16_t id, uint8_t cmd, const uint8_t *p, size_t n) {
  out[0] = id & 0xFF;
  out[1] = id >> 8;
  out[2] = cmd;
  for (size_t i = 0; i < n; i++) out[3 + i] = p[i];
  uint16_t c = crc16(out, 3 + n);
  out[3 + n] = c & 0xFF;
  out[4 + n] = c >> 8;
  return 5 + n;
}

inline bool valid(const uint8_t *b, size_t n) {
  return n >= 5 && crc16(b, n - 2) == (uint16_t)(b[n - 2] | (b[n - 1] << 8));
}

}
