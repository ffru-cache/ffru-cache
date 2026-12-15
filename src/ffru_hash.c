/*
 * MurmurHash2 (32-bit) and MurmurHash64A, by Austin Appleby, who placed the
 * algorithm and its source code in the public domain.
 *
 * Words are read with memcpy so that keys need not be aligned.  Like the
 * reference code, the result depends on the byte order of the machine.
 */
#include "ffru_hash.h"

#include <string.h>

uint64_t ffru_murmurhash64a(const void *key, int len, uint64_t seed) {
  const uint64_t m = 0xc6a4a7935bd1e995ULL;
  const int r = 47;
  uint64_t h = seed ^ ((uint64_t)len * m);
  const unsigned char *data = (const unsigned char *)key;
  const unsigned char *end = data + (size_t)(len >> 3) * 8;

  while (data != end) {
    uint64_t k;
    memcpy(&k, data, sizeof k);
    data += 8;
    k *= m;
    k ^= k >> r;
    k *= m;
    h ^= k;
    h *= m;
  }

  switch (len & 7) {
    case 7: h ^= (uint64_t)data[6] << 48; /* fall through */
    case 6: h ^= (uint64_t)data[5] << 40; /* fall through */
    case 5: h ^= (uint64_t)data[4] << 32; /* fall through */
    case 4: h ^= (uint64_t)data[3] << 24; /* fall through */
    case 3: h ^= (uint64_t)data[2] << 16; /* fall through */
    case 2: h ^= (uint64_t)data[1] << 8;  /* fall through */
    case 1: h ^= (uint64_t)data[0];
            h *= m;
  }

  h ^= h >> r;
  h *= m;
  h ^= h >> r;
  return h;
}

uint64_t ffru_murmurhash32(const void *key, int len, uint64_t seed) {
  const uint32_t m = 0x5bd1e995u;
  const int r = 24;
  uint32_t h = (uint32_t)(seed ^ (uint64_t)len);
  const unsigned char *data = (const unsigned char *)key;

  while (len >= 4) {
    uint32_t k;
    memcpy(&k, data, sizeof k);
    k *= m;
    k ^= k >> r;
    k *= m;
    h *= m;
    h ^= k;
    data += 4;
    len -= 4;
  }

  switch (len) {
    case 3: h ^= (uint32_t)data[2] << 16; /* fall through */
    case 2: h ^= (uint32_t)data[1] << 8;  /* fall through */
    case 1: h ^= (uint32_t)data[0];
            h *= m;
  }

  h ^= h >> 13;
  h *= m;
  h ^= h >> 15;
  return h;
}
