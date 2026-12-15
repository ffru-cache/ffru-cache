/*
 * Ground-truth driver.
 *
 * Replays a deterministic workload against the ORIGINAL dissertation code
 * (the `memoization` repository, strategies nri_* / nru_*) and prints a digest
 * of everything observable: results of every operation, the raw table, the
 * timestamp bookkeeping, and every insertion / usage / eviction event.
 * tests/test_golden.c computes the same digest for this library; the two must
 * agree.  See README.md in this directory.
 *
 * The original keeps its state in file-scope globals, so this file includes
 * memo.c textually to read that state without modifying it.  Build with
 *   -DMEMO_C_PATH='"/path/to/memoization/memo.c"'
 */
#include MEMO_C_PATH

#include "../../tests/support/digest.h"
#include "../../tests/support/workload.h"

static uint64_t gt_digest = DIGEST_INIT;
static int64_t gt_hits = 0;
static FILE *gt_dump = NULL;
static int64_t gt_op_index = 0;

static void gt_event_hook(uint8_t operation, uint8_t eviction, int64_t new_key,
                          int64_t old_key, uint8_t result, int16_t new_timestamp,
                          int16_t old_timestamp) {
  if (eviction == EVICTION) nru.num_evictions++; /* as both original loggers do */
  gt_digest = digest_event(gt_digest, operation, eviction, new_key, old_key, result,
                           new_timestamp, old_timestamp);
  if (gt_dump) {
    fprintf(gt_dump, "  event %d %d %lld %lld %d %d %d\n", operation, eviction,
            (long long)new_key, (long long)old_key, result, new_timestamp, old_timestamp);
  }
}

static void *gt_read(void *ctx, const unsigned char *key) {
  (void)ctx;
  return cache_read((unsigned char *)key);
}

static void *gt_write(void *ctx, const unsigned char *key) {
  (void)ctx;
  return cache_write((unsigned char *)key);
}

static void gt_after_op(void *ctx, int op, const unsigned char *key, void *result) {
  (void)ctx;
  uint64_t h = gt_digest;
  size_t slot = (size_t)(cache.key_length + cache.value_length + 1);
  h = digest_i64(h, op);
  h = digest_bytes(h, key, (size_t)cache.key_length);
  h = digest_i64(h, result != NULL);
  if (result != NULL) h = digest_bytes(h, result, (size_t)cache.value_length);
  h = digest_i64(h, nru.time);
  h = digest_i64(h, nru.queue_head);
  for (int g = 0; g < nru.d_recent_timestamps; g++) h = digest_i64(h, nru.recent_timestamp[g]);
  for (int g = 0; g < nru.k_timestamps; g++) h = digest_i64(h, nru.timestamp_count[g]);
  h = digest_bytes(h, cache.table[0], (size_t)cache.capacity * slot);
  h = digest_i64(h, nru.num_evictions);
  h = digest_i64(h, test.probes_this_insertion);
  for (int g = 0; g < 4; g++) h = digest_i64(h, (int64_t)cuckoo.seed[g]);
  gt_digest = h;
  if (op == WL_OP_READ && result != NULL) gt_hits++;
  if (gt_dump) {
    fprintf(gt_dump, "%lld %c %d time=%d head=%d evictions=%lld probes=%lld digest=%016llx\n",
            (long long)gt_op_index, op == WL_OP_READ ? 'r' : 'w', result != NULL, nru.time,
            nru.queue_head, (long long)nru.num_evictions,
            (long long)test.probes_this_insertion, (unsigned long long)h);
  }
  gt_op_index++;
}

int main(int argc, char **argv) {
  wl_spec spec = {WL_MEMO_UNIFORM, 1, 1, 0, 0, 0};
  const char *out_fname = NULL;
  int keep_original_logger = 0;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--wl_kind") == 0 && i + 1 < argc) spec.kind = (wl_kind)atoi(argv[++i]);
    else if (strcmp(argv[i], "--wl_seed") == 0 && i + 1 < argc) spec.seed = strtoull(argv[++i], NULL, 10);
    else if (strcmp(argv[i], "--wl_universe") == 0 && i + 1 < argc) spec.universe = strtoull(argv[++i], NULL, 10);
    else if (strcmp(argv[i], "--wl_ops") == 0 && i + 1 < argc) spec.ops = atoll(argv[++i]);
    else if (strcmp(argv[i], "--gt_out") == 0 && i + 1 < argc) out_fname = argv[++i];
    else if (strcmp(argv[i], "--gt_dump") == 0 && i + 1 < argc) gt_dump = fopen(argv[++i], "w");
    else if (strcmp(argv[i], "--memo_cache_eviction_log_fname") == 0) keep_original_logger = 1;
  }
  init_memo(argc, argv);
  /* With --memo_cache_eviction_log_fname the original's own logger stays in
     place (to compare the text logs); otherwise events go into the digest. */
  if (!keep_original_logger) write_to_cache_eviction_log_ = gt_event_hook;
  spec.key_length = (size_t)cache.key_length;
  spec.value_length = (size_t)cache.value_length;

  unsigned char *key = malloc(spec.key_length);
  wl_target target = {NULL, gt_read, gt_write, gt_after_op};
  wl_run(&spec, &target, key);
  free(key);

  FILE *out = out_fname ? fopen(out_fname, "w") : stderr;
  fprintf(out, "%016llx hits=%lld evictions=%lld\n", (unsigned long long)gt_digest,
          (long long)gt_hits, (long long)nru.num_evictions);
  if (out_fname) fclose(out);
  if (gt_dump) fclose(gt_dump);
  return 0;
}
