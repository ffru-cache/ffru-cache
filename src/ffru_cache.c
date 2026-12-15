/* Cache lifecycle, parameter validation, and the public read / write path. */
#include "ffru_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint64_t initial_seed[FFRU_MAX_CUCKOO_K] = {1234567, 1234568, 1234569, 1234570};

static const char *const strategy_names[] = {
    "ffri_clock",          "ffri_d_drunken",          "ffru_clock_absolute",
    "ffru_d_drunken_absolute", "ffru_clock_relative", "ffru_d_drunken_relative"};
#define STRATEGY_COUNT ((int)(sizeof strategy_names / sizeof strategy_names[0]))

const char *ffru_strategy_name(ffru_strategy strategy) {
  if ((int)strategy < 0 || (int)strategy >= STRATEGY_COUNT) return "unknown";
  return strategy_names[strategy];
}

bool ffru_strategy_from_name(const char *name, ffru_strategy *out) {
  if (name == NULL || out == NULL) return false;
  for (int i = 0; i < STRATEGY_COUNT; i++) {
    if (strcmp(name, strategy_names[i]) == 0) {
      *out = (ffru_strategy)i;
      return true;
    }
  }
  return false;
}

const char *ffru_status_message(ffru_status status) {
  switch (status) {
    case FFRU_OK: return "ok";
    case FFRU_ERR_INVALID_ARGUMENT: return "invalid argument";
    case FFRU_ERR_CUCKOO_K: return "cuckoo_k must be 2, 3 or 4";
    case FFRU_ERR_CAPACITY: return "capacity must be 4 * cuckoo_k * 2^n";
    case FFRU_ERR_TIMESTAMPS: return "timestamps must satisfy 2 <= D < K <= 127";
    case FFRU_ERR_ITEMS_PER_TIMESTAMP:
      return "items per timestamp must satisfy N/K < floor(a*N) < N/D";
    case FFRU_ERR_NO_MEMORY: return "out of memory";
  }
  return "unknown status";
}

void ffru_emit(ffru_cache *c, ffru_event_type type, const unsigned char *key, int timestamp) {
  if (c->on_event != NULL) c->on_event(c->event_user_data, type, key, timestamp);
}

/* For conditions the cache cannot recover from mid-insertion. */
void ffru_fatal(const char *message) {
  fprintf(stderr, "ffru: fatal: %s\n", message);
  abort();
}

static void split_strategy(ffru_strategy strategy, ffrh_expiry *expiry, ffrh_read_mode *read_mode) {
  switch (strategy) {
    case FFRU_STRATEGY_FFRI_CLOCK:
      *expiry = FFRH_CLOCK; *read_mode = FFRH_READ_IGNORED; break;
    case FFRU_STRATEGY_FFRI_D_DRUNKEN:
      *expiry = FFRH_D_DRUNKEN; *read_mode = FFRH_READ_IGNORED; break;
    case FFRU_STRATEGY_FFRU_CLOCK_ABSOLUTE:
      *expiry = FFRH_CLOCK; *read_mode = FFRH_READ_ABSOLUTE; break;
    case FFRU_STRATEGY_FFRU_D_DRUNKEN_ABSOLUTE:
      *expiry = FFRH_D_DRUNKEN; *read_mode = FFRH_READ_ABSOLUTE; break;
    case FFRU_STRATEGY_FFRU_CLOCK_RELATIVE:
      *expiry = FFRH_CLOCK; *read_mode = FFRH_READ_RELATIVE; break;
    case FFRU_STRATEGY_FFRU_D_DRUNKEN_RELATIVE:
      *expiry = FFRH_D_DRUNKEN; *read_mode = FFRH_READ_RELATIVE; break;
  }
}

static bool valid_capacity(int64_t capacity, int cuckoo_k) {
  int64_t t = 4 * (int64_t)cuckoo_k;
  while (t < capacity) t *= 2;
  return t == capacity;
}

static ffru_status validate(const ffru_config *config) {
  if ((int)config->strategy < 0 || (int)config->strategy >= STRATEGY_COUNT) return FFRU_ERR_INVALID_ARGUMENT;
  if (config->hash != FFRU_HASH_MURMUR64A && config->hash != FFRU_HASH_MURMUR32) return FFRU_ERR_INVALID_ARGUMENT;
  if (config->key_length < 1 || config->value_length < 1) return FFRU_ERR_INVALID_ARGUMENT;
  if (config->key_length > INT32_MAX / 2 || config->value_length > INT32_MAX / 2) return FFRU_ERR_INVALID_ARGUMENT;
  if (config->cuckoo_k < 2 || config->cuckoo_k > FFRU_MAX_CUCKOO_K) return FFRU_ERR_CUCKOO_K;
  if (config->capacity < 1 || !valid_capacity(config->capacity, config->cuckoo_k)) return FFRU_ERR_CAPACITY;

  int k = config->k_timestamps, d = config->d_recent_timestamps;
  if (d < 2 || k <= d || k > 127) return FFRU_ERR_TIMESTAMPS;

  double a = config->a_items_per_timestamp;
  double n = (double)config->capacity;
  if (!(a > 1.0 / k) || !(a < 1.0 / d)) return FFRU_ERR_ITEMS_PER_TIMESTAMP;
  /* The same bounds must survive rounding a*N down to a whole number of items:
     with K * floor(a N) <= N every timestamp can fill up at once, and then no
     timestamp is left to move on to. */
  double max_items = (double)(int64_t)(n * a);
  if (!(n / k < max_items) || !(max_items < n / d)) return FFRU_ERR_ITEMS_PER_TIMESTAMP;
  return FFRU_OK;
}

/* Puts the clock and its bookkeeping back to their initial state. */
static void reset_timestamps(ffru_cache *c) {
  c->time = 0;
  c->queue_head = 0;
  for (int g = 0; g < c->k_timestamps; g++) c->timestamp_count[g] = 0;
  for (int g = 0; g < c->d_recent_timestamps; g++) c->recent_timestamp[g] = g;
}

static void empty_table(ffru_cache *c) {
  for (int64_t pos = 0; pos < c->capacity; pos++) *ffru_slot_timestamp(c, pos) = FFRU_SLOT_EMPTY;
}

ffru_status ffru_cache_create(const ffru_config *config, ffru_cache **out) {
  if (config == NULL || out == NULL) return FFRU_ERR_INVALID_ARGUMENT;
  *out = NULL;
  ffru_status status = validate(config);
  if (status != FFRU_OK) return status;

  ffru_cache *c = calloc(1, sizeof *c);
  if (c == NULL) return FFRU_ERR_NO_MEMORY;

  c->capacity = config->capacity;
  c->key_length = config->key_length;
  c->value_length = config->value_length;
  c->slot_size = c->key_length + c->value_length + 1;
  c->table = calloc((size_t)c->capacity, c->slot_size);
  c->timestamp_count = calloc((size_t)config->k_timestamps, sizeof *c->timestamp_count);
  c->recent_timestamp = calloc((size_t)config->d_recent_timestamps, sizeof *c->recent_timestamp);
  if (c->table == NULL || c->timestamp_count == NULL || c->recent_timestamp == NULL) {
    ffru_cache_destroy(c);
    return FFRU_ERR_NO_MEMORY;
  }

  c->cuckoo_k = config->cuckoo_k;
  c->hash = (config->hash == FFRU_HASH_MURMUR32) ? ffru_murmurhash32 : ffru_murmurhash64a;
  memcpy(c->seed, initial_seed, sizeof c->seed);
  c->mask = c->capacity / c->cuckoo_k - 1;
  for (int g = 0; g < c->cuckoo_k; g++) c->offset[g] = g * (c->capacity / c->cuckoo_k);
  c->expected_load_factor = (c->cuckoo_k == 2) ? 0.5 : (c->cuckoo_k == 3) ? 0.75 : 0.9;

  c->strategy = config->strategy;
  split_strategy(c->strategy, &c->expiry, &c->read_mode);
  int k = c->k_timestamps = config->k_timestamps;
  int d = c->d_recent_timestamps = config->d_recent_timestamps;
  double a = c->a_items_per_timestamp = config->a_items_per_timestamp;
  c->e_most_recent_timestamps = (d <= 2) ? 1 : (d <= 4) ? 2 : d - (int)((double)d / 2.0);
  c->max_items_per_timestamp = (int64_t)((double)c->capacity * a);
  c->freshness = ((double)d - 1.0) * ((double)k * a - 1.0) / ((double)k - (double)d);
  c->expected_item_recency = (int64_t)(c->freshness * (double)c->capacity);

  c->on_event = config->on_event;
  c->event_user_data = config->event_user_data;

  empty_table(c);
  reset_timestamps(c);
  *out = c;
  return FFRU_OK;
}

void ffru_cache_destroy(ffru_cache *c) {
  if (c == NULL) return;
  for (size_t i = 0; i < c->scratch_allocated; i++) free(c->scratch[i].key);
  free(c->scratch);
  free(c->recent_timestamp);
  free(c->timestamp_count);
  free(c->table);
  free(c);
}

void ffru_cache_clear(ffru_cache *c) {
  empty_table(c);
  reset_timestamps(c);
  c->table_was_rebuilt = false;
}

void *ffru_cache_read(ffru_cache *c, const void *key) {
  c->stats.reads++;
  c->stats.probes_last_operation = 0;
  int64_t pos = ffru_cuckoo_lookup(c, key);
  if (pos >= c->capacity) return NULL;
  c->stats.hits++;
  ffrh_refresh_on_read(c, pos);
  return ffru_slot_value(c, pos);
}

/* Recounts the items carrying each timestamp from the table. */
static void recount_timestamps(ffru_cache *c) {
  for (int g = 0; g < c->k_timestamps; g++) c->timestamp_count[g] = 0;
  for (int64_t pos = 0; pos < c->capacity; pos++) {
    if (ffru_slot_occupied(c, pos)) c->timestamp_count[*ffru_slot_timestamp(c, pos)]++;
  }
}

void *ffru_cache_write(ffru_cache *c, const void *key) {
  c->stats.writes++;
  c->stats.probes_last_operation = 0;
  if (ffru_cuckoo_lookup(c, key) < c->capacity) return NULL; /* already cached */

  /* The value starts out zeroed; the caller fills it in through the pointer
     returned below. */
  unsigned char zero_value[64];
  unsigned char *value = zero_value;
  if (c->value_length > sizeof zero_value) {
    value = calloc(1, c->value_length);
    if (value == NULL) ffru_fatal("out of memory during insertion");
  } else {
    memset(zero_value, 0, sizeof zero_value);
  }
  c->rebuilds_this_insertion = 0;
  ffru_cuckoo_insert(c, key, value, (unsigned char)c->time);
  if (value != zero_value) free(value);

  int64_t pos = ffru_cuckoo_lookup(c, key);
  if (pos >= c->capacity) return NULL;

  c->stats.insertions++;
  ffru_emit(c, FFRU_EVENT_INSERTION, key, c->time);
  c->timestamp_count[c->time]++;
  if (c->table_was_rebuilt) {
    /* A rebuild moves and may evict items; start again from the table. */
    recount_timestamps(c);
    c->table_was_rebuilt = false;
  }
  ffrh_advance_time_if_full(c);
  return ffru_slot_value(c, pos);
}

bool ffru_cache_get(ffru_cache *c, const void *key, void *value_out) {
  const void *value = ffru_cache_read(c, key);
  if (value == NULL) return false;
  memcpy(value_out, value, c->value_length);
  return true;
}

bool ffru_cache_add(ffru_cache *c, const void *key, const void *value) {
  void *slot = ffru_cache_write(c, key);
  if (slot == NULL) return false;
  memcpy(slot, value, c->value_length);
  return true;
}

bool ffru_cache_contains(const ffru_cache *c, const void *key) {
  return ffru_cuckoo_lookup(c, key) < c->capacity;
}

void ffru_cache_get_stats(const ffru_cache *c, ffru_stats *out) { *out = c->stats; }

int64_t ffru_cache_item_count(const ffru_cache *c) {
  int64_t n = 0;
  for (int64_t pos = 0; pos < c->capacity; pos++) {
    if (ffru_slot_occupied(c, pos)) n++;
  }
  return n;
}

double ffru_cache_load_factor(const ffru_cache *c) {
  int64_t n = 0;
  for (int64_t pos = 0; pos < c->capacity; pos++) {
    if (!ffrh_slot_available(c, pos)) n++;
  }
  return (double)n / (double)c->capacity;
}

int64_t ffru_cache_capacity(const ffru_cache *c) { return c->capacity; }
int64_t ffru_cache_max_items_per_timestamp(const ffru_cache *c) { return c->max_items_per_timestamp; }
int ffru_cache_e_most_recent_timestamps(const ffru_cache *c) { return c->e_most_recent_timestamps; }
double ffru_cache_expected_load_factor(const ffru_cache *c) { return c->expected_load_factor; }
double ffru_cache_freshness(const ffru_cache *c) { return c->freshness; }
int64_t ffru_cache_expected_item_recency(const ffru_cache *c) { return c->expected_item_recency; }
