/* MurmurHash2 variants used to place keys in the cuckoo table. */
#ifndef FFRU_HASH_H
#define FFRU_HASH_H

#include <stdint.h>

typedef uint64_t (*ffru_hash_fn)(const void *key, int len, uint64_t seed);

uint64_t ffru_murmurhash64a(const void *key, int len, uint64_t seed);
uint64_t ffru_murmurhash32(const void *key, int len, uint64_t seed);

#endif /* FFRU_HASH_H */
