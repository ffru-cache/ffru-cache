/*
 * Consistency checks on the internal bookkeeping of a cache.
 *
 * These are diagnostics for tests and debugging, kept apart from the cache
 * itself: they are O(capacity) and the cache never calls them.
 */
#ifndef FFRU_FFRU_CHECK_H
#define FFRU_FFRU_CHECK_H

#include "ffru/ffru.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  FFRU_CHECK_OK = 0,
  FFRU_CHECK_TIMESTAMP_COUNTS_INACCURATE,     /* per-timestamp counters disagree with the table */
  FFRU_CHECK_RECENT_TIMESTAMPS_DUPLICATED,    /* D_DRUNKEN queue holds a timestamp twice        */
  FFRU_CHECK_MAX_ITEMS_PER_TIMESTAMP_EXCEEDED,/* current timestamp is over its limit            */
  FFRU_CHECK_NEGATIVE_TIMESTAMP_COUNT,
  FFRU_CHECK_ALL_TIMESTAMPS_FULL,             /* no timestamp has room left                     */
  FFRU_CHECK_CURRENT_TIME_INVALID,            /* current timestamp outside [0, K)               */
  FFRU_CHECK_ITEM_MISPLACED                   /* an item sits in a slot none of its hashes name */
} ffru_check_result;

/* Runs every check and returns the first failure, or FFRU_CHECK_OK. */
ffru_check_result ffru_check_invariants(const ffru_cache *cache);

const char *ffru_check_message(ffru_check_result result);

#ifdef __cplusplus
}
#endif

#endif /* FFRU_FFRU_CHECK_H */
