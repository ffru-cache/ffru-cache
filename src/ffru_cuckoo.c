/*
 * k-ary cuckoo hashing over the slot table.  The table is split into k equal
 * sub-tables; hash function g places a key in sub-table g.  A slot may be
 * taken if it is empty or holds an expired item (see ffrh_timestamps.c), which
 * is how eviction happens.
 */
#include "ffru_internal.h"

#include <stdlib.h>
#include <string.h>

int64_t ffru_cuckoo_position(const ffru_cache *c, const unsigned char *key, int g) {
  return (int64_t)(c->hash(key, (int)c->key_length, c->seed[g]) & (uint64_t)c->mask) +
         c->offset[g];
}

int64_t ffru_cuckoo_lookup(const ffru_cache *c, const unsigned char *key) {
  for (int g = 0; g < c->cuckoo_k; g++) {
    int64_t pos = ffru_cuckoo_position(c, key, g);
    if (ffru_slot_occupied(c, pos) && memcmp(ffru_slot_key(c, pos), key, c->key_length) == 0) {
      return pos;
    }
  }
  return c->capacity;
}

/*
 * Insertion recurses (insert -> rebuild -> insert), and every level needs
 * buffers for the item it is carrying, so the buffers form a stack that grows
 * on demand and is reused by later insertions.  The stack itself may move when
 * it grows, but the buffers it points to never do, so frames are handed out by
 * value.
 */
static ffru_scratch scratch_push(ffru_cache *c) {
  if (c->scratch_depth == c->scratch_allocated) {
    size_t n = c->scratch_allocated ? c->scratch_allocated * 2 : 4;
    ffru_scratch *grown = realloc(c->scratch, n * sizeof *grown);
    if (grown == NULL) ffru_fatal("out of memory during cuckoo insertion");
    c->scratch = grown;
    for (size_t i = c->scratch_allocated; i < n; i++) {
      unsigned char *block = malloc(2 * (c->key_length + c->value_length));
      if (block == NULL) ffru_fatal("out of memory during cuckoo insertion");
      c->scratch[i].key = block;
      c->scratch[i].value = block + c->key_length;
      c->scratch[i].swap_key = c->scratch[i].value + c->value_length;
      c->scratch[i].swap_value = c->scratch[i].swap_key + c->key_length;
    }
    c->scratch_allocated = n;
  }
  return c->scratch[c->scratch_depth++];
}

static void scratch_pop(ffru_cache *c) { c->scratch_depth--; }

static void store(ffru_cache *c, int64_t pos, const unsigned char *key,
                  const unsigned char *value, unsigned char timestamp) {
  memcpy(ffru_slot_key(c, pos), key, c->key_length);
  memcpy(ffru_slot_value(c, pos), value, c->value_length);
  *ffru_slot_timestamp(c, pos) = timestamp;
}

/* Stores the item if the slot can be taken, evicting an expired occupant. */
static bool try_place(ffru_cache *c, int64_t pos, const unsigned char *key,
                      const unsigned char *value, unsigned char timestamp) {
  c->stats.probes_last_operation++;
  if (!ffrh_slot_available(c, pos)) return false;
  if (ffrh_slot_expired(c, pos)) ffrh_evict(c, pos);
  store(c, pos, key, value, timestamp);
  return true;
}

static void rebuild(ffru_cache *c);

void ffru_cuckoo_insert(ffru_cache *c, const unsigned char *key, const unsigned char *value,
                        unsigned char timestamp) {
  ffru_scratch s = scratch_push(c);
  memcpy(s.key, key, c->key_length);
  memcpy(s.value, value, c->value_length);

  /* Try each of the key's k slots, starting from a sub-table derived from its
     first hash. */
  int64_t pos = 0;
  int j = (int)(ffru_cuckoo_position(c, s.key, 0) % c->cuckoo_k);
  for (int i = 0; i < c->cuckoo_k; i++) {
    j = (j + 1) % c->cuckoo_k;
    pos = ffru_cuckoo_position(c, s.key, j);
    if (try_place(c, pos, s.key, s.value, timestamp)) {
      scratch_pop(c);
      return;
    }
  }

  /* All k slots hold live items: displace the occupant of the last one probed
     and try to re-home it in its other k - 1 slots, repeatedly. */
  for (int64_t round = 0; round < c->capacity * c->cuckoo_k; round++) {
    unsigned char swap_timestamp = *ffru_slot_timestamp(c, pos);
    memcpy(s.swap_key, ffru_slot_key(c, pos), c->key_length);
    memcpy(s.swap_value, ffru_slot_value(c, pos), c->value_length);
    store(c, pos, s.key, s.value, timestamp);
    memcpy(s.key, s.swap_key, c->key_length);
    memcpy(s.value, s.swap_value, c->value_length);
    timestamp = swap_timestamp;

    for (int i = 0; i < c->cuckoo_k - 1; i++) {
      j = (j + 1) % c->cuckoo_k;
      pos = ffru_cuckoo_position(c, s.key, j);
      if (try_place(c, pos, s.key, s.value, timestamp)) {
        scratch_pop(c);
        return;
      }
    }
  }

  /* Give up on the current hash functions: rehash everything, then place the
     item still in hand. */
  rebuild(c);
  c->table_was_rebuilt = true;
  ffru_cuckoo_insert(c, s.key, s.value, timestamp);
  scratch_pop(c);
}

/* Changes the hash seeds and re-inserts every item, in place. */
static void rebuild(ffru_cache *c) {
  for (int g = 0; g < FFRU_MAX_CUCKOO_K; g++) c->seed[g] += (uint64_t)c->cuckoo_k;
  c->stats.rebuilds++;
  c->rebuilds_this_insertion++;
  if (c->rebuilds_this_insertion > FFRU_MAX_CUCKOO_REBUILDS) {
    ffru_fatal("cuckoo rebuild failed after too many attempts; the table is too "
               "full for these parameters");
  }

  ffru_scratch s = scratch_push(c);
  for (int64_t f = 0; f < c->capacity; f++) {
    if (!ffru_slot_occupied(c, f)) continue;
    unsigned char timestamp = *ffru_slot_timestamp(c, f);
    memcpy(s.key, ffru_slot_key(c, f), c->key_length);
    memcpy(s.value, ffru_slot_value(c, f), c->value_length);
    *ffru_slot_timestamp(c, f) = FFRU_SLOT_EMPTY;
    ffru_cuckoo_insert(c, s.key, s.value, timestamp);
  }
  scratch_pop(c);
}
