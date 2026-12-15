/*
 * Memoizing a recursive function with a small FFRU cache.
 *
 * The cache has far fewer slots than there are subproblems, so entries are
 * evicted and recomputed as needed; the answer is the same either way.
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ffru/ffru.h"

static ffru_cache *cache;

static uint64_t fibonacci(uint64_t n) {
  if (n < 2) return n;
  uint64_t result;
  if (ffru_cache_get(cache, &n, &result)) return result;

  result = fibonacci(n - 1) + fibonacci(n - 2);
  ffru_cache_add(cache, &n, &result);
  return result;
}

int main(void) {
  ffru_config config;
  memset(&config, 0, sizeof config);
  config.strategy = FFRU_STRATEGY_FFRU_D_DRUNKEN_ABSOLUTE;
  config.key_length = sizeof(uint64_t);
  config.value_length = sizeof(uint64_t);
  config.capacity = 32;              /* 4 * cuckoo_k * 2^n */
  config.cuckoo_k = 2;
  config.k_timestamps = 8;           /* K */
  config.d_recent_timestamps = 2;    /* D */
  config.a_items_per_timestamp = 0.2;/* 1/K < a < 1/D */

  ffru_status status = ffru_cache_create(&config, &cache);
  if (status != FFRU_OK) {
    fprintf(stderr, "ffru_cache_create: %s\n", ffru_status_message(status));
    return EXIT_FAILURE;
  }

  printf("fibonacci(90) = %" PRIu64 "\n", fibonacci(90));

  ffru_stats stats;
  ffru_cache_get_stats(cache, &stats);
  printf("reads %" PRId64 ", hits %" PRId64 ", insertions %" PRId64 ", evictions %" PRId64 "\n",
         stats.reads, stats.hits, stats.insertions, stats.evictions);
  ffru_cache_destroy(cache);
  return EXIT_SUCCESS;
}
