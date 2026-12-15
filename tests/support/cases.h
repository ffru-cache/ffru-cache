/*
 * Reader for the case files in tests/golden.  One case per line:
 *
 *   name strategy cuckoo_k capacity K D a key_length value_length hash
 *   workload seed universe ops [digest hits=H evictions=E]
 */
#ifndef FFRU_TEST_CASES_H
#define FFRU_TEST_CASES_H

#include <stdio.h>
#include <string.h>

#include "ffru/ffru.h"
#include "workload.h"

typedef struct {
  char name[32];
  ffru_config config;
  wl_spec workload;
  int has_expected;
  unsigned long long digest;
  long long hits;
  long long evictions;
} test_case;

/* Returns 1 if a case was read, 0 at end of file, -1 on a malformed line. */
static inline int test_case_read(FILE *fp, test_case *tc) {
  char line[512], strategy[64], hash[32];
  for (;;) {
    if (fgets(line, sizeof line, fp) == NULL) return 0;
    if (line[0] != '#' && line[0] != '\n') break;
  }
  memset(tc, 0, sizeof *tc);
  long long capacity, ops;
  unsigned long long seed, universe;
  int cuckoo_k, k, d, key_length, value_length, kind;
  double a;
  int n = sscanf(line, "%31s %63s %d %lld %d %d %lf %d %d %31s %d %llu %llu %lld %llx hits=%lld evictions=%lld",
                 tc->name, strategy, &cuckoo_k, &capacity, &k, &d, &a, &key_length, &value_length,
                 hash, &kind, &seed, &universe, &ops, &tc->digest, &tc->hits, &tc->evictions);
  if (n != 14 && n != 17) return -1;
  tc->has_expected = (n == 17);
  if (!ffru_strategy_from_name(strategy, &tc->config.strategy)) return -1;
  if (strcmp(hash, "murmurhash64a") == 0) tc->config.hash = FFRU_HASH_MURMUR64A;
  else if (strcmp(hash, "murmurhash32") == 0) tc->config.hash = FFRU_HASH_MURMUR32;
  else return -1;
  tc->config.cuckoo_k = cuckoo_k;
  tc->config.capacity = capacity;
  tc->config.k_timestamps = k;
  tc->config.d_recent_timestamps = d;
  tc->config.a_items_per_timestamp = a;
  tc->config.key_length = (size_t)key_length;
  tc->config.value_length = (size_t)value_length;
  tc->workload.kind = (wl_kind)kind;
  tc->workload.seed = seed;
  tc->workload.universe = universe;
  tc->workload.ops = ops;
  tc->workload.key_length = (size_t)key_length;
  tc->workload.value_length = (size_t)value_length;
  return 1;
}

#endif /* FFRU_TEST_CASES_H */
