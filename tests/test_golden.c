/*
 * Equivalence with the original dissertation implementation.
 *
 * tests/golden/expected.txt holds, for a set of configurations and workloads,
 * a digest produced by running the original code under tools/ground_truth.
 * The digest covers the result of every operation, every insertion / usage /
 * eviction event, and after every operation the complete table, the timestamp
 * bookkeeping and the hash seeds.  This test recomputes it for the library.
 *
 * tests/golden/rejected.txt lists configurations the original accepted but
 * whose own self-checks then failed; the library must refuse them.
 *
 * Usage: test_golden [expected.txt [rejected.txt]] [--dump case-name]
 */
#include <stdlib.h>
#include <string.h>

#include "../src/ffru_internal.h"
#include "support/cases.h"
#include "support/digest.h"
#include "support/test.h"
#include "support/workload.h"

typedef struct {
  ffru_cache *cache;
  uint64_t digest;
  long long hits;
  long long op_index;
  FILE *dump;
} run_state;

static void on_event(void *user_data, ffru_event_type type, const unsigned char *key, int timestamp) {
  run_state *rs = user_data;
  int64_t k = digest_legacy_key(key);
  int64_t e[7] = {0};
  switch (type) {
    case FFRU_EVENT_INSERTION:
      e[0] = EV_OP_WRITE; e[1] = EV_INSERTION; e[2] = k; e[3] = -1; e[4] = 1; e[5] = timestamp; e[6] = -1;
      break;
    case FFRU_EVENT_USAGE:
      e[0] = EV_OP_READ; e[1] = EV_USAGE; e[2] = -1; e[3] = k; e[4] = 1; e[5] = -1; e[6] = -1;
      break;
    case FFRU_EVENT_EVICTION:
      e[0] = EV_OP_WRITE; e[1] = EV_EVICTION; e[2] = -1; e[3] = k; e[4] = 1; e[5] = -1; e[6] = -1;
      break;
  }
  rs->digest = digest_event(rs->digest, e[0], e[1], e[2], e[3], e[4], e[5], e[6]);
  if (rs->dump) {
    fprintf(rs->dump, "  event %lld %lld %lld %lld %lld %lld %lld\n", (long long)e[0], (long long)e[1],
            (long long)e[2], (long long)e[3], (long long)e[4], (long long)e[5], (long long)e[6]);
  }
}

static void *do_read(void *ctx, const unsigned char *key) {
  return ffru_cache_read(((run_state *)ctx)->cache, key);
}

static void *do_write(void *ctx, const unsigned char *key) {
  return ffru_cache_write(((run_state *)ctx)->cache, key);
}

static void after_op(void *ctx, int op, const unsigned char *key, void *result) {
  run_state *rs = ctx;
  const ffru_cache *c = rs->cache;
  uint64_t h = rs->digest;
  h = digest_i64(h, op);
  h = digest_bytes(h, key, c->key_length);
  h = digest_i64(h, result != NULL);
  if (result != NULL) h = digest_bytes(h, result, c->value_length);
  h = digest_i64(h, c->time);
  h = digest_i64(h, c->queue_head);
  for (int g = 0; g < c->d_recent_timestamps; g++) h = digest_i64(h, c->recent_timestamp[g]);
  for (int g = 0; g < c->k_timestamps; g++) h = digest_i64(h, c->timestamp_count[g]);
  h = digest_bytes(h, c->table, (size_t)c->capacity * c->slot_size);
  h = digest_i64(h, c->stats.evictions);
  h = digest_i64(h, c->stats.probes_last_operation);
  for (int g = 0; g < 4; g++) h = digest_i64(h, (int64_t)c->seed[g]);
  rs->digest = h;
  if (op == WL_OP_READ && result != NULL) rs->hits++;
  if (rs->dump) {
    fprintf(rs->dump, "%lld %c %d time=%d head=%d evictions=%lld probes=%lld digest=%016llx\n",
            rs->op_index, op == WL_OP_READ ? 'r' : 'w', result != NULL, c->time, c->queue_head,
            (long long)c->stats.evictions, (long long)c->stats.probes_last_operation,
            (unsigned long long)h);
  }
  rs->op_index++;
}

static void run_expected(const char *path, const char *dump_case) {
  FILE *fp = fopen(path, "r");
  CHECK_MSG(fp != NULL, "cannot open %s", path);
  if (fp == NULL) return;
  test_case tc;
  int r, cases = 0;
  while ((r = test_case_read(fp, &tc)) == 1) {
    CHECK_MSG(tc.has_expected, "%s has no expected digest", tc.name);
    run_state rs = {NULL, DIGEST_INIT, 0, 0, NULL};
    if (dump_case != NULL && strcmp(dump_case, tc.name) == 0) rs.dump = stdout;
    tc.config.on_event = on_event;
    tc.config.event_user_data = &rs;
    ffru_status status = ffru_cache_create(&tc.config, &rs.cache);
    CHECK_MSG(status == FFRU_OK, "%s: %s", tc.name, ffru_status_message(status));
    if (status != FFRU_OK) continue;

    unsigned char *key = malloc(tc.workload.key_length);
    wl_target target = {&rs, do_read, do_write, after_op};
    wl_run(&tc.workload, &target, key);
    free(key);

    ffru_stats stats;
    ffru_cache_get_stats(rs.cache, &stats);
    CHECK_MSG(rs.digest == tc.digest, "%s: digest %016llx, expected %016llx", tc.name,
              (unsigned long long)rs.digest, tc.digest);
    CHECK_MSG(rs.hits == tc.hits, "%s: %lld hits, expected %lld", tc.name, rs.hits, tc.hits);
    CHECK_MSG(stats.evictions == tc.evictions, "%s: %lld evictions, expected %lld", tc.name,
              (long long)stats.evictions, tc.evictions);
    CHECK(stats.hits == rs.hits);
    ffru_cache_destroy(rs.cache);
    cases++;
  }
  CHECK_MSG(r == 0, "malformed line in %s", path);
  CHECK_MSG(cases > 0, "no cases in %s", path);
  fclose(fp);
}

static void run_rejected(const char *path) {
  FILE *fp = fopen(path, "r");
  CHECK_MSG(fp != NULL, "cannot open %s", path);
  if (fp == NULL) return;
  test_case tc;
  int r;
  while ((r = test_case_read(fp, &tc)) == 1) {
    ffru_cache *cache = NULL;
    ffru_status status = ffru_cache_create(&tc.config, &cache);
    CHECK_MSG(status == FFRU_ERR_ITEMS_PER_TIMESTAMP, "%s: %s", tc.name, ffru_status_message(status));
    CHECK(cache == NULL);
    ffru_cache_destroy(cache);
  }
  CHECK_MSG(r == 0, "malformed line in %s", path);
  fclose(fp);
}

int main(int argc, char **argv) {
  const char *expected = "tests/golden/expected.txt";
  const char *rejected = "tests/golden/rejected.txt";
  const char *dump_case = NULL;
  int positional = 0;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--dump") == 0 && i + 1 < argc) dump_case = argv[++i];
    else if (positional++ == 0) expected = argv[i];
    else rejected = argv[i];
  }
  run_expected(expected, dump_case);
  if (dump_case == NULL) run_rejected(rejected);
  TEST_SUMMARY("test_golden");
}
