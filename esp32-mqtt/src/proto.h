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

inline size_t buildRssiReq(uint8_t *out, uint16_t id) {
  const uint8_t p[5] = {0x01, 0x02, 0x00, 0x00, 0x00};
  return build(out, id, 0xD5, p, sizeof p);
}

struct Rssi {
  uint16_t gw;
  int rssiFwd;
  int rssiRet;
  int snrFwd;
  int snrRet;
};

static const size_t RSSI_RESP_LEN = 13;

inline bool parseRssiResp(const uint8_t *b, uint16_t id, Rssi &r) {
  if ((uint16_t)(b[0] | (b[1] << 8)) != id || b[2] != 0xD5) return false;
  if (!valid(b, RSSI_RESP_LEN)) return false;
  r.gw = b[3] | (b[4] << 8);
  r.rssiFwd = -(int)b[5];
  r.rssiRet = -(int)b[6];
  r.snrFwd = (int8_t)b[7];
  r.snrRet = (int8_t)b[8];
  return true;
}

struct RssiScanner {
  uint8_t win[RSSI_RESP_LEN];
  size_t n = 0;

  void reset() { n = 0; }

  bool push(uint8_t c, uint16_t id, Rssi &r) {
    if (n < RSSI_RESP_LEN) {
      win[n++] = c;
    } else {
      for (size_t i = 1; i < RSSI_RESP_LEN; i++) win[i - 1] = win[i];
      win[RSSI_RESP_LEN - 1] = c;
    }
    if (n == RSSI_RESP_LEN && parseRssiResp(win, id, r)) {
      n = 0;
      return true;
    }
    return false;
  }
};

}
