/*
 * ffru-cache: Far From Recently Used (FFRU) and Far From Recently Inserted
 * (FFRI) caching on top of cuckoo hashing.
 *
 * A cache is a fixed-size table of slots.  Every slot stores a key, a value
 * and a one-byte timestamp.  Items are located with k-ary cuckoo hashing.
 * Time is divided into K timestamps; an item whose timestamp is no longer
 * "recent" is expired, and an expired item is evicted lazily, at the moment an
 * insertion needs its slot.  FFRI stamps items when they are inserted; FFRU
 * also re-stamps them when they are read.  "FFRH" (Far From Recently Handled)
 * names the machinery the two share.
 *
 * A cache object is not thread-safe; use one per thread or lock around it.
 */
#ifndef FFRU_FFRU_H
#define FFRU_FFRU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ffru_cache ffru_cache;

typedef enum {
  FFRU_OK = 0,
  FFRU_ERR_INVALID_ARGUMENT,     /* NULL pointer, zero key or value length, ...   */
  FFRU_ERR_CUCKOO_K,             /* cuckoo_k must be 2, 3 or 4                    */
  FFRU_ERR_CAPACITY,             /* capacity must be 4 * cuckoo_k * 2^n           */
  FFRU_ERR_TIMESTAMPS,           /* need 2 <= D < K <= 127                        */
  FFRU_ERR_ITEMS_PER_TIMESTAMP,  /* need N/K < floor(a*N) < N/D (so 1/K < a < 1/D)*/
  FFRU_ERR_NO_MEMORY
} ffru_status;

/*
 * The six strategies are the combinations of
 *   - what refreshes an item:  FFRI (insertion only) or FFRU (insertion and read);
 *   - how timestamps expire:   CLOCK (the timestamp after the current one, in
 *     cyclic order, is expired) or D_DRUNKEN (every timestamp outside a queue of
 *     the D most recently used ones is expired; the next timestamp is the least
 *     populated expired one);
 *   - for FFRU, how a read refreshes: ABSOLUTE (always) or RELATIVE (not when
 *     the item already carries one of the E most recent timestamps).
 */
typedef enum {
  FFRU_STRATEGY_FFRI_CLOCK = 0,
  FFRU_STRATEGY_FFRI_D_DRUNKEN,
  FFRU_STRATEGY_FFRU_CLOCK_ABSOLUTE,
  FFRU_STRATEGY_FFRU_D_DRUNKEN_ABSOLUTE,
  FFRU_STRATEGY_FFRU_CLOCK_RELATIVE,
  FFRU_STRATEGY_FFRU_D_DRUNKEN_RELATIVE
} ffru_strategy;

typedef enum {
  FFRU_HASH_MURMUR64A = 0, /* default */
  FFRU_HASH_MURMUR32
} ffru_hash_algorithm;

typedef enum {
  FFRU_EVENT_INSERTION = 0, /* a new key entered the cache                     */
  FFRU_EVENT_USAGE,         /* an FFRU read found its key                      */
  FFRU_EVENT_EVICTION       /* an expired item was overwritten by an insertion */
} ffru_event_type;

/*
 * Optional observer.  `key` points at key_length bytes that are only valid
 * during the call.  `timestamp` is the timestamp given to an inserted item and
 * -1 for the other events.  The callback must not call back into the cache.
 */
typedef void (*ffru_event_fn)(void *user_data, ffru_event_type type,
                              const unsigned char *key, int timestamp);

typedef struct {
  ffru_strategy strategy;
  ffru_hash_algorithm hash;
  size_t key_length;            /* bytes per key, >= 1                           */
  size_t value_length;          /* bytes per value, >= 1                         */
  int64_t capacity;             /* N: number of slots, 4 * cuckoo_k * 2^n        */
  int cuckoo_k;                 /* number of hash functions / sub-tables: 2..4   */
  int k_timestamps;             /* K                                             */
  int d_recent_timestamps;      /* D                                             */
  double a_items_per_timestamp; /* a: a timestamp is full once it holds          */
                                /* floor(a * N) items                            */
  ffru_event_fn on_event;       /* may be NULL                                   */
  void *event_user_data;
} ffru_config;

typedef struct {
  int64_t reads;                  /* calls to ffru_cache_read                    */
  int64_t writes;                 /* calls to ffru_cache_write                   */
  int64_t hits;                   /* reads that found their key                  */
  int64_t insertions;             /* writes that stored a new key                */
  int64_t evictions;
  int64_t rebuilds;               /* cuckoo rehashes since creation              */
  int64_t probes_last_operation;  /* slots probed by the last write              */
} ffru_stats;

/* Creates a cache.  On success stores it in *out and returns FFRU_OK. */
ffru_status ffru_cache_create(const ffru_config *config, ffru_cache **out);
void ffru_cache_destroy(ffru_cache *cache);

/*
 * Two equivalent ways to use a cache:
 *
 *   ffru_cache_get / ffru_cache_add   copy values out of and into the cache;
 *   ffru_cache_read / ffru_cache_write return a pointer to the value bytes
 *                                      inside the table.
 *
 * The pointers are NOT aligned for any type wider than a byte, so access them
 * with memcpy (or use get / add), and they are valid only until the next
 * write, add or clear on the same cache.
 */

/* Copies the value of a cached key into value_out (value_length bytes) and
   returns true; returns false if the key is not cached.  Same effects as
   ffru_cache_read. */
bool ffru_cache_get(ffru_cache *cache, const void *key, void *value_out);

/* Inserts a key with a copy of value (value_length bytes) and returns true;
   returns false, changing nothing, if the key is already cached.  Same effects
   as ffru_cache_write. */
bool ffru_cache_add(ffru_cache *cache, const void *key, const void *value);

/*
 * Looks a key up.  Returns a pointer to its value_length value bytes, or NULL
 * if the key is not cached.  Under the FFRU strategies a hit refreshes the
 * item.
 */
void *ffru_cache_read(ffru_cache *cache, const void *key);

/*
 * Inserts a key that is not cached yet and returns a pointer to its (zeroed)
 * value bytes for the caller to fill in.  Returns NULL, and changes nothing,
 * if the key is already cached: read it and update the value in place instead.
 */
void *ffru_cache_write(ffru_cache *cache, const void *key);

/* Pure lookup: no refresh, no statistics, no events. */
bool ffru_cache_contains(const ffru_cache *cache, const void *key);

/* Empties the cache and restarts its clock.  Hash seeds are kept. */
void ffru_cache_clear(ffru_cache *cache);

void ffru_cache_get_stats(const ffru_cache *cache, ffru_stats *out);

/* Number of cached items, counting expired ones that are still in their slot. */
int64_t ffru_cache_item_count(const ffru_cache *cache);
/* Fraction of slots holding an item that has not expired. */
double ffru_cache_load_factor(const ffru_cache *cache);

int64_t ffru_cache_capacity(const ffru_cache *cache);
/* floor(a * N): the number of items after which a timestamp is full. */
int64_t ffru_cache_max_items_per_timestamp(const ffru_cache *cache);
/* E: how many of the most recent timestamps a RELATIVE read leaves alone. */
int ffru_cache_e_most_recent_timestamps(const ffru_cache *cache);
/* alpha: the load factor the cuckoo table is expected to sustain. */
double ffru_cache_expected_load_factor(const ffru_cache *cache);
/* phi = (D - 1)(K a - 1) / (K - D). */
double ffru_cache_freshness(const ffru_cache *cache);
/* floor(phi * N). */
int64_t ffru_cache_expected_item_recency(const ffru_cache *cache);

const char *ffru_strategy_name(ffru_strategy strategy);
/* Parses "ffri_clock", "ffru_d_drunken_relative", ...  Returns false if unknown. */
bool ffru_strategy_from_name(const char *name, ffru_strategy *out);
const char *ffru_status_message(ffru_status status);

#ifdef __cplusplus
}
#endif

#endif /* FFRU_FFRU_H */
