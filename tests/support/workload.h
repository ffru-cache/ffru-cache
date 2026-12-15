/*
 * Deterministic synthetic workloads shared by the test suite and by the
 * ground-truth driver (tools/ground_truth).  Header-only and free of any
 * dependency on the library so that both sides replay exactly the same
 * sequence of operations.
 */
#ifndef FFRU_TEST_WORKLOAD_H
#define FFRU_TEST_WORKLOAD_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
  WL_MEMO_UNIFORM = 0, /* read; on a miss, write the same key (memoization) */
  WL_MEMO_SKEWED = 1,  /* same, keys drawn from a skewed distribution       */
  WL_MIXED_UNIFORM = 2,/* independent random reads and writes               */
  WL_MIXED_SKEWED = 3
} wl_kind;

enum { WL_OP_READ = 0, WL_OP_WRITE = 1 };

/* What a workload needs from the cache under test. */
typedef struct {
  void *ctx;
  void *(*read)(void *ctx, const unsigned char *key);
  void *(*write)(void *ctx, const unsigned char *key);
  /* Called after every operation, once the value (if any) has been stored. */
  void (*after_op)(void *ctx, int op, const unsigned char *key, void *result);
} wl_target;

typedef struct {
  wl_kind kind;
  uint64_t seed;
  uint64_t universe; /* number of distinct keys */
  int64_t ops;       /* number of draws */
  size_t key_length;
  size_t value_length;
} wl_spec;

static inline uint64_t wl_next(uint64_t *state) { /* splitmix64 */
  uint64_t z = (*state += 0x9e3779b97f4a7c15ULL);
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
  return z ^ (z >> 31);
}

static inline uint64_t wl_draw_key(const wl_spec *s, uint64_t *state) {
  uint64_t r = wl_next(state);
  if (s->kind == WL_MEMO_SKEWED || s->kind == WL_MIXED_SKEWED) {
    /* min of three uniform draws: small ids are much more popular */
    uint64_t a = r % s->universe;
    uint64_t b = wl_next(state) % s->universe;
    uint64_t c = wl_next(state) % s->universe;
    uint64_t m = a < b ? a : b;
    return m < c ? m : c;
  }
  return r % s->universe;
}

static inline void wl_fill_key(const wl_spec *s, uint64_t id, unsigned char *key) {
  for (size_t i = 0; i < s->key_length; i++) {
    unsigned char b = (unsigned char)(id >> (8 * (i % 8)));
    key[i] = (i < 8) ? b : (unsigned char)(b ^ (unsigned char)i);
  }
}

static inline void wl_fill_value(const wl_spec *s, uint64_t id, int64_t op_index,
                                 unsigned char *value) {
  for (size_t i = 0; i < s->value_length; i++) {
    value[i] = (unsigned char)(id * 31u + (uint64_t)i + (uint64_t)op_index);
  }
}

/* Replays the workload against the target.  key must hold key_length bytes. */
static inline void wl_run(const wl_spec *s, const wl_target *t, unsigned char *key) {
  uint64_t state = s->seed;
  int memo = (s->kind == WL_MEMO_UNIFORM || s->kind == WL_MEMO_SKEWED);
  for (int64_t i = 0; i < s->ops; i++) {
    uint64_t id = wl_draw_key(s, &state);
    wl_fill_key(s, id, key);
    int do_write = memo ? 0 : (int)(wl_next(&state) & 1u);
    if (!do_write) {
      void *v = t->read(t->ctx, key);
      t->after_op(t->ctx, WL_OP_READ, key, v);
      if (memo && v == NULL) do_write = 1;
    }
    if (do_write) {
      void *v = t->write(t->ctx, key);
      if (v != NULL) wl_fill_value(s, id, i, (unsigned char *)v);
      t->after_op(t->ctx, WL_OP_WRITE, key, v);
    }
  }
}

#endif /* FFRU_TEST_WORKLOAD_H */
