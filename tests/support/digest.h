/*
 * FNV-1a (64-bit) folding helpers used to condense the complete observable
 * state of a cache into one number per run.  Shared with the ground-truth
 * driver so that both implementations are digested identically.
 */
#ifndef FFRU_TEST_DIGEST_H
#define FFRU_TEST_DIGEST_H

#include <stddef.h>
#include <stdint.h>

#define DIGEST_INIT 0xcbf29ce484222325ULL

static inline uint64_t digest_bytes(uint64_t h, const void *p, size_t n) {
  const unsigned char *b = (const unsigned char *)p;
  for (size_t i = 0; i < n; i++) {
    h ^= b[i];
    h *= 0x100000001b3ULL;
  }
  return h;
}

static inline uint64_t digest_i64(uint64_t h, int64_t v) {
  unsigned char b[8];
  uint64_t u = (uint64_t)v;
  for (int i = 0; i < 8; i++) b[i] = (unsigned char)(u >> (8 * i));
  return digest_bytes(h, b, 8);
}

/* Event tuples, in the layout of the original cache eviction log. */
enum { EV_OP_READ = 0, EV_OP_WRITE = 1 };
enum { EV_EVICTION = 3, EV_INSERTION = 4, EV_USAGE = 7 };

static inline uint64_t digest_event(uint64_t h, int64_t operation, int64_t event,
                                    int64_t new_key, int64_t old_key, int64_t result,
                                    int64_t new_timestamp, int64_t old_timestamp) {
  h = digest_i64(h, operation);
  h = digest_i64(h, event);
  h = digest_i64(h, new_key);
  h = digest_i64(h, old_key);
  h = digest_i64(h, result);
  h = digest_i64(h, new_timestamp);
  return digest_i64(h, old_timestamp);
}

/* The original logged keys as an integer built from their first four bytes. */
static inline int64_t digest_legacy_key(const unsigned char *key) {
  return (int64_t)(int32_t)((uint32_t)key[3] << 24) + (int64_t)(key[2] * 65536) +
         (int64_t)(key[1] * 256) + (int64_t)key[0];
}

#endif /* FFRU_TEST_DIGEST_H */
