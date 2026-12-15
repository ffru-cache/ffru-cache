/*
 * Runs workloads over every configuration in tests/golden/expected.txt and,
 * after every single operation, checks
 *   - the cache's internal consistency (ffru_check_invariants), and
 *   - its contents against a simple model kept by this test: a key is cached
 *     exactly when it was inserted and has not been evicted since, and a read
 *     returns the value last stored for it.
 * The second part is the black-box form of the original's check that a cuckoo
 * rebuild never loses an item.
 *
 * Usage: test_invariants [expected.txt]
 */
#include <stdlib.h>
#include <string.h>

#include "ffru/ffru.h"
#include "ffru/ffru_check.h"
#include "support/cases.h"
#include "support/test.h"
#include "support/workload.h"

typedef struct {
  ffru_cache *cache;
  const test_case *tc;
  const wl_spec *spec;
  unsigned char *present;   /* per key id */
  unsigned char *values;    /* per key id: the value last stored */
  int64_t present_count;
  int64_t op_index;
  unsigned char *scratch_key;
} model;

static uint64_t key_id(const wl_spec *spec, const unsigned char *key) {
  uint64_t id = 0;
  size_t n = spec->key_length < 8 ? spec->key_length : 8;
  for (size_t i = 0; i < n; i++) id |= (uint64_t)key[i] << (8 * i);
  return id;
}

static void on_event(void *user_data, ffru_event_type type, const unsigned char *key, int timestamp) {
  model *m = user_data;
  (void)timestamp;
  uint64_t id = key_id(m->spec, key);
  CHECK(id < m->spec->universe);
  if (id >= m->spec->universe) return;
  if (type == FFRU_EVENT_INSERTION) {
    CHECK(!m->present[id]);
    m->present_count += !m->present[id];
    m->present[id] = 1;
  } else if (type == FFRU_EVENT_EVICTION) {
    CHECK(m->present[id]);
    m->present_count -= m->present[id];
    m->present[id] = 0;
  } else {
    CHECK(m->present[id]);
  }
}

static void *do_read(void *ctx, const unsigned char *key) {
  model *m = ctx;
  uint64_t id = key_id(m->spec, key);
  int expected = m->present[id];
  unsigned char *value = ffru_cache_read(m->cache, key);
  CHECK_MSG((value != NULL) == expected, "%s op %lld: read disagrees with model", m->tc->name,
            (long long)m->op_index);
  if (value != NULL && expected) {
    CHECK_MSG(memcmp(value, m->values + id * m->spec->value_length, m->spec->value_length) == 0,
              "%s op %lld: wrong value", m->tc->name, (long long)m->op_index);
  }
  return value;
}

static void *do_write(void *ctx, const unsigned char *key) {
  model *m = ctx;
  uint64_t id = key_id(m->spec, key);
  int was_present = m->present[id];
  void *value = ffru_cache_write(m->cache, key);
  CHECK_MSG((value != NULL) == !was_present, "%s op %lld: write disagrees with model",
            m->tc->name, (long long)m->op_index);
  return value;
}

static void sweep(model *m) {
  for (uint64_t id = 0; id < m->spec->universe; id++) {
    wl_fill_key(m->spec, id, m->scratch_key);
    CHECK_MSG(ffru_cache_contains(m->cache, m->scratch_key) == (m->present[id] != 0),
              "%s op %lld: key %llu", m->tc->name, (long long)m->op_index, (unsigned long long)id);
  }
  CHECK(ffru_cache_item_count(m->cache) == m->present_count);
}

static void after_op(void *ctx, int op, const unsigned char *key, void *result) {
  model *m = ctx;
  uint64_t id = key_id(m->spec, key);
  /* wl_run has stored the value by now; remember it for later reads. */
  if (op == WL_OP_WRITE && result != NULL) {
    memcpy(m->values + id * m->spec->value_length, result, m->spec->value_length);
  }
  ffru_check_result check = ffru_check_invariants(m->cache);
  CHECK_MSG(check == FFRU_CHECK_OK, "%s op %lld: %s", m->tc->name, (long long)m->op_index,
            ffru_check_message(check));
  CHECK(ffru_cache_contains(m->cache, key) == (m->present[id] != 0));
  if (m->op_index % 257 == 0) sweep(m);
  m->op_index++;
}

static void run_case(test_case *tc, uint64_t seed_offset) {
  wl_spec spec = tc->workload;
  spec.seed += seed_offset;
  if (spec.ops > 3000) spec.ops = 3000;

  model m;
  memset(&m, 0, sizeof m);
  m.tc = tc;
  m.spec = &spec;
  m.present = calloc(spec.universe, 1);
  m.values = calloc(spec.universe, spec.value_length);
  m.scratch_key = malloc(spec.key_length);
  tc->config.on_event = on_event;
  tc->config.event_user_data = &m;
  ffru_status status = ffru_cache_create(&tc->config, &m.cache);
  CHECK_MSG(status == FFRU_OK, "%s: %s", tc->name, ffru_status_message(status));
  if (status == FFRU_OK) {
    unsigned char *key = malloc(spec.key_length);
    wl_target target = {&m, do_read, do_write, after_op};
    wl_run(&spec, &target, key);
    sweep(&m);
    free(key);

    ffru_stats stats;
    ffru_cache_get_stats(m.cache, &stats);
    CHECK(stats.insertions - stats.evictions == m.present_count);
    ffru_cache_destroy(m.cache);
  }
  free(m.scratch_key);
  free(m.values);
  free(m.present);
}

int main(int argc, char **argv) {
  const char *path = argc > 1 ? argv[1] : "tests/golden/expected.txt";
  FILE *fp = fopen(path, "r");
  CHECK_MSG(fp != NULL, "cannot open %s", path);
  if (fp != NULL) {
    test_case tc;
    int r, cases = 0;
    while ((r = test_case_read(fp, &tc)) == 1) {
      run_case(&tc, 0);       /* the workload the golden test uses */
      run_case(&tc, 7777777); /* and a different one */
      cases++;
    }
    CHECK_MSG(r == 0, "malformed line in %s", path);
    CHECK(cases > 0);
    fclose(fp);
  }
  TEST_SUMMARY("test_invariants");
}
