/*
 * Internal layout of a cache, shared by the library's translation units and
 * by white-box tests.  Not part of the public interface.
 */
#ifndef FFRU_INTERNAL_H
#define FFRU_INTERNAL_H

#include "ffru/ffru.h"
#include "ffru_hash.h"

/* Reserved timestamp bytes; real timestamps are 0 .. K-1 with K <= 127. */
#define FFRU_SLOT_EMPTY 255
#define FFRU_SLOT_DELETED 254

#define FFRU_MAX_CUCKOO_K 4
#define FFRU_MAX_CUCKOO_REBUILDS 100000 /* per insertion */

typedef enum { FFRH_CLOCK, FFRH_D_DRUNKEN } ffrh_expiry;
typedef enum { FFRH_READ_IGNORED /* FFRI */, FFRH_READ_ABSOLUTE, FFRH_READ_RELATIVE } ffrh_read_mode;

/* Buffers for one level of insertion; see ffru_cuckoo.c. */
typedef struct {
  unsigned char *key;      /* item being placed            */
  unsigned char *value;
  unsigned char *swap_key; /* item displaced from its slot */
  unsigned char *swap_value;
} ffru_scratch;

struct ffru_cache {
  /* Table: capacity slots of [key | value | timestamp byte]. */
  unsigned char *table;
  int64_t capacity;
  size_t key_length;
  size_t value_length;
  size_t slot_size;

  /* Cuckoo hashing: sub-table g covers slots [offset[g], offset[g] + mask]. */
  int cuckoo_k;
  ffru_hash_fn hash;
  uint64_t seed[FFRU_MAX_CUCKOO_K];
  int64_t offset[FFRU_MAX_CUCKOO_K];
  int64_t mask;
  int64_t rebuilds_this_insertion;
  bool table_was_rebuilt;
  double expected_load_factor; /* alpha */

  /* FFRH timestamps. */
  ffru_strategy strategy;
  ffrh_expiry expiry;
  ffrh_read_mode read_mode;
  int k_timestamps;             /* K */
  int d_recent_timestamps;      /* D */
  int e_most_recent_timestamps; /* E */
  double a_items_per_timestamp; /* a */
  int64_t max_items_per_timestamp; /* floor(a N) */
  int64_t *timestamp_count;     /* items per timestamp, K entries */
  int *recent_timestamp;        /* D_DRUNKEN: circular queue of the D recent timestamps */
  int queue_head;               /* D_DRUNKEN: index of the newest entry */
  int time;                     /* current timestamp */
  double freshness;             /* phi */
  int64_t expected_item_recency;

  ffru_stats stats;
  ffru_event_fn on_event;
  void *event_user_data;

  ffru_scratch *scratch;
  size_t scratch_depth;
  size_t scratch_allocated;
};

static inline unsigned char *ffru_slot_key(const ffru_cache *c, int64_t pos) {
  return c->table + (size_t)pos * c->slot_size;
}
static inline unsigned char *ffru_slot_value(const ffru_cache *c, int64_t pos) {
  return ffru_slot_key(c, pos) + c->key_length;
}
static inline unsigned char *ffru_slot_timestamp(const ffru_cache *c, int64_t pos) {
  return ffru_slot_key(c, pos) + c->key_length + c->value_length;
}
static inline bool ffru_slot_occupied(const ffru_cache *c, int64_t pos) {
  unsigned char t = *ffru_slot_timestamp(c, pos);
  return t != FFRU_SLOT_EMPTY && t != FFRU_SLOT_DELETED;
}

/* ffru_cache.c */
void ffru_emit(ffru_cache *c, ffru_event_type type, const unsigned char *key, int timestamp);
void ffru_fatal(const char *message);

/* ffru_cuckoo.c */
int64_t ffru_cuckoo_position(const ffru_cache *c, const unsigned char *key, int g);
/* Returns the slot holding key, or c->capacity if it is not in the table. */
int64_t ffru_cuckoo_lookup(const ffru_cache *c, const unsigned char *key);
void ffru_cuckoo_insert(ffru_cache *c, const unsigned char *key, const unsigned char *value,
                        unsigned char timestamp);

/* ffrh_timestamps.c */
bool ffrh_slot_available(const ffru_cache *c, int64_t pos);
bool ffrh_slot_expired(const ffru_cache *c, int64_t pos);
void ffrh_evict(ffru_cache *c, int64_t pos);
void ffrh_advance_time_if_full(ffru_cache *c);
void ffrh_refresh_on_read(ffru_cache *c, int64_t pos);

#endif /* FFRU_INTERNAL_H */
