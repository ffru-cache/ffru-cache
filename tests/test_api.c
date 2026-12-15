/* Unit tests of the public interface. */
#include <string.h>

#include "ffru/ffru.h"
#include "ffru/ffru_check.h"
#include "support/test.h"

static ffru_config base_config(void) {
  ffru_config config;
  memset(&config, 0, sizeof config);
  config.strategy = FFRU_STRATEGY_FFRU_D_DRUNKEN_ABSOLUTE;
  config.hash = FFRU_HASH_MURMUR64A;
  config.key_length = sizeof(uint64_t);
  config.value_length = sizeof(uint64_t);
  config.capacity = 128;
  config.cuckoo_k = 2;
  config.k_timestamps = 8;
  config.d_recent_timestamps = 2;
  config.a_items_per_timestamp = 0.2;
  return config;
}

static ffru_status create_status(const ffru_config *config) {
  ffru_cache *cache = NULL;
  ffru_status status = ffru_cache_create(config, &cache);
  CHECK((status == FFRU_OK) == (cache != NULL));
  ffru_cache_destroy(cache);
  return status;
}

static void test_validation(void) {
  ffru_config c = base_config();
  ffru_cache *cache = NULL;
  CHECK(create_status(&c) == FFRU_OK);
  CHECK(ffru_cache_create(NULL, &cache) == FFRU_ERR_INVALID_ARGUMENT);
  CHECK(ffru_cache_create(&c, NULL) == FFRU_ERR_INVALID_ARGUMENT);

  c = base_config(); c.key_length = 0;
  CHECK(create_status(&c) == FFRU_ERR_INVALID_ARGUMENT);
  c = base_config(); c.value_length = 0;
  CHECK(create_status(&c) == FFRU_ERR_INVALID_ARGUMENT);
  c = base_config(); c.strategy = (ffru_strategy)6;
  CHECK(create_status(&c) == FFRU_ERR_INVALID_ARGUMENT);

  c = base_config(); c.cuckoo_k = 1;
  CHECK(create_status(&c) == FFRU_ERR_CUCKOO_K);
  c = base_config(); c.cuckoo_k = 5;
  CHECK(create_status(&c) == FFRU_ERR_CUCKOO_K);

  /* Capacity must be 4 * cuckoo_k * 2^n. */
  c = base_config(); c.capacity = 100;
  CHECK(create_status(&c) == FFRU_ERR_CAPACITY);
  c = base_config(); c.capacity = 0;
  CHECK(create_status(&c) == FFRU_ERR_CAPACITY);
  c = base_config(); c.capacity = 4;
  CHECK(create_status(&c) == FFRU_ERR_CAPACITY);
  c = base_config(); c.cuckoo_k = 3; c.capacity = 128;
  CHECK(create_status(&c) == FFRU_ERR_CAPACITY);
  c = base_config(); c.cuckoo_k = 3; c.capacity = 96; c.a_items_per_timestamp = 0.3;
  CHECK(create_status(&c) == FFRU_OK);
  c = base_config(); c.cuckoo_k = 4; c.capacity = 64; c.a_items_per_timestamp = 0.4;
  CHECK(create_status(&c) == FFRU_OK);

  /* 2 <= D < K <= 127 */
  c = base_config(); c.d_recent_timestamps = 1;
  CHECK(create_status(&c) == FFRU_ERR_TIMESTAMPS);
  c = base_config(); c.d_recent_timestamps = 8;
  CHECK(create_status(&c) == FFRU_ERR_TIMESTAMPS);
  c = base_config(); c.k_timestamps = 128;
  CHECK(create_status(&c) == FFRU_ERR_TIMESTAMPS);

  /* 1/K < a < 1/D, also after rounding a*N down */
  c = base_config(); c.a_items_per_timestamp = 0.125;
  CHECK(create_status(&c) == FFRU_ERR_ITEMS_PER_TIMESTAMP);
  c = base_config(); c.a_items_per_timestamp = 0.5;
  CHECK(create_status(&c) == FFRU_ERR_ITEMS_PER_TIMESTAMP);
  c = base_config(); c.a_items_per_timestamp = 0.126; /* floor(0.126 * 128) = 16 = N/K */
  CHECK(create_status(&c) == FFRU_ERR_ITEMS_PER_TIMESTAMP);
}

static void test_derived_parameters(void) {
  ffru_config c = base_config();
  ffru_cache *cache = NULL;
  CHECK(ffru_cache_create(&c, &cache) == FFRU_OK);
  if (cache == NULL) return;
  CHECK(ffru_cache_capacity(cache) == 128);
  CHECK(ffru_cache_max_items_per_timestamp(cache) == 25);
  CHECK(ffru_cache_e_most_recent_timestamps(cache) == 1);
  CHECK(ffru_cache_expected_load_factor(cache) == 0.5);
  double phi = ffru_cache_freshness(cache); /* (2-1)(8*0.2-1)/(8-2) = 0.1 */
  CHECK(phi > 0.0999 && phi < 0.1001);
  CHECK(ffru_cache_expected_item_recency(cache) == 12);
  CHECK(ffru_cache_item_count(cache) == 0);
  CHECK(ffru_cache_load_factor(cache) == 0.0);
  ffru_cache_destroy(cache);

  static const int d[] = {2, 3, 4, 5, 6, 7, 16};
  static const int e[] = {1, 2, 2, 3, 3, 4, 8};
  for (size_t i = 0; i < sizeof d / sizeof d[0]; i++) {
    c = base_config();
    c.capacity = 4096;
    c.k_timestamps = 100;
    c.d_recent_timestamps = d[i];
    c.a_items_per_timestamp = 0.02;
    CHECK(ffru_cache_create(&c, &cache) == FFRU_OK);
    if (cache == NULL) continue;
    CHECK(ffru_cache_e_most_recent_timestamps(cache) == e[i]);
    ffru_cache_destroy(cache);
  }
}

static void test_read_write(void) {
  ffru_config c = base_config();
  ffru_cache *cache = NULL;
  CHECK(ffru_cache_create(&c, &cache) == FFRU_OK);
  if (cache == NULL) return;

  uint64_t key = 42, other = 43, value = 0, stored;
  CHECK(ffru_cache_read(cache, &key) == NULL);
  CHECK(!ffru_cache_get(cache, &key, &value));
  CHECK(!ffru_cache_contains(cache, &key));

  /* Pointer interface: the value bytes are unaligned, so go through memcpy. */
  unsigned char *slot = ffru_cache_write(cache, &key);
  CHECK(slot != NULL);
  if (slot != NULL) {
    memcpy(&stored, slot, sizeof stored);
    CHECK(stored == 0); /* new values start out zeroed */
    stored = 1764;
    memcpy(slot, &stored, sizeof stored);
  }
  CHECK(ffru_cache_contains(cache, &key));
  CHECK(!ffru_cache_contains(cache, &other));
  CHECK(ffru_cache_item_count(cache) == 1);
  CHECK(ffru_cache_get(cache, &key, &value) && value == 1764);

  /* Writing a cached key is refused and leaves its value alone. */
  CHECK(ffru_cache_write(cache, &key) == NULL);
  stored = 5;
  CHECK(!ffru_cache_add(cache, &key, &stored));
  CHECK(ffru_cache_get(cache, &key, &value) && value == 1764);
  /* Updating in place goes through the pointer a read returns. */
  slot = ffru_cache_read(cache, &key);
  CHECK(slot != NULL);
  stored = 7;
  if (slot != NULL) memcpy(slot, &stored, sizeof stored);
  CHECK(ffru_cache_get(cache, &key, &value) && value == 7);

  /* Copying interface. */
  stored = 99;
  CHECK(ffru_cache_add(cache, &other, &stored));
  CHECK(ffru_cache_get(cache, &other, &value) && value == 99);

  ffru_stats stats;
  ffru_cache_get_stats(cache, &stats);
  CHECK(stats.reads == 7);
  CHECK(stats.hits == 5);
  CHECK(stats.writes == 4);
  CHECK(stats.insertions == 2);
  CHECK(stats.evictions == 0);
  CHECK(ffru_check_invariants(cache) == FFRU_CHECK_OK);

  ffru_cache_clear(cache);
  CHECK(!ffru_cache_contains(cache, &key));
  CHECK(ffru_cache_item_count(cache) == 0);
  CHECK(ffru_check_invariants(cache) == FFRU_CHECK_OK);
  slot = ffru_cache_write(cache, &key);
  CHECK(slot != NULL && slot[0] == 0);
  ffru_cache_destroy(cache);
  ffru_cache_destroy(NULL); /* allowed */
}

typedef struct {
  int insertions, usages, evictions;
  int last_insertion_timestamp;
  uint64_t last_key;
} event_log;

static void record_event(void *user_data, ffru_event_type type, const unsigned char *key, int timestamp) {
  event_log *log = user_data;
  memcpy(&log->last_key, key, sizeof log->last_key);
  switch (type) {
    case FFRU_EVENT_INSERTION:
      log->insertions++;
      log->last_insertion_timestamp = timestamp;
      break;
    case FFRU_EVENT_USAGE:
      log->usages++;
      CHECK(timestamp == -1);
      break;
    case FFRU_EVENT_EVICTION:
      log->evictions++;
      CHECK(timestamp == -1);
      break;
  }
}

/* Events agree with the statistics, and only FFRU reports usage. */
static void test_events(ffru_strategy strategy, int expect_usage) {
  event_log log;
  memset(&log, 0, sizeof log);
  ffru_config c = base_config();
  c.strategy = strategy;
  c.cuckoo_k = 4;
  c.capacity = 64;
  c.k_timestamps = 4;
  c.a_items_per_timestamp = 0.27;
  c.on_event = record_event;
  c.event_user_data = &log;
  ffru_cache *cache = NULL;
  CHECK(ffru_cache_create(&c, &cache) == FFRU_OK);
  if (cache == NULL) return;

  for (uint64_t i = 0; i < 2000; i++) {
    uint64_t key = (i * 7919u) % 500u;
    uint64_t value;
    if (!ffru_cache_get(cache, &key, &value)) {
      int added = ffru_cache_add(cache, &key, &key);
      CHECK(added);
      if (added) {
        CHECK(log.last_key == key);
        CHECK(log.last_insertion_timestamp >= 0 && log.last_insertion_timestamp < c.k_timestamps);
      }
    } else {
      CHECK(value == key);
    }
  }
  ffru_stats stats;
  ffru_cache_get_stats(cache, &stats);
  CHECK(log.insertions == stats.insertions);
  CHECK(log.evictions == stats.evictions);
  CHECK(log.evictions > 0);
  CHECK(log.usages == (expect_usage ? stats.hits : 0));
  CHECK(ffru_cache_item_count(cache) == stats.insertions - stats.evictions);
  CHECK(ffru_cache_load_factor(cache) > 0.0 && ffru_cache_load_factor(cache) <= 1.0);
  ffru_cache_destroy(cache);
}

/* Keys and values of awkward sizes, including values too big for the stack buffer. */
static void test_sizes(size_t key_length, size_t value_length) {
  ffru_config c = base_config();
  c.key_length = key_length;
  c.value_length = value_length;
  ffru_cache *cache = NULL;
  CHECK(ffru_cache_create(&c, &cache) == FFRU_OK);
  if (cache == NULL) return;
  unsigned char key[32], expected[200];
  for (int i = 0; i < 30; i++) {
    memset(key, i + 1, sizeof key);
    unsigned char *value = ffru_cache_write(cache, key);
    CHECK(value != NULL);
    if (value != NULL) memset(value, 0x80 + i, value_length);
  }
  for (int i = 0; i < 30; i++) {
    memset(key, i + 1, sizeof key);
    memset(expected, 0x80 + i, sizeof expected);
    unsigned char *value = ffru_cache_read(cache, key);
    CHECK(value != NULL && memcmp(value, expected, value_length) == 0);
  }
  CHECK(ffru_check_invariants(cache) == FFRU_CHECK_OK);
  ffru_cache_destroy(cache);
}

static void test_names(void) {
  for (int s = 0; s < 6; s++) {
    ffru_strategy parsed;
    CHECK(ffru_strategy_from_name(ffru_strategy_name((ffru_strategy)s), &parsed));
    CHECK(parsed == (ffru_strategy)s);
  }
  ffru_strategy parsed;
  CHECK(strcmp(ffru_strategy_name(FFRU_STRATEGY_FFRI_CLOCK), "ffri_clock") == 0);
  CHECK(strcmp(ffru_strategy_name(FFRU_STRATEGY_FFRU_D_DRUNKEN_RELATIVE), "ffru_d_drunken_relative") == 0);
  CHECK(!ffru_strategy_from_name("nru_clock_absolute", &parsed)); /* the pre-rename name */
  CHECK(!ffru_strategy_from_name("lru", &parsed));
  CHECK(!ffru_strategy_from_name(NULL, &parsed));
  for (int s = 0; s <= FFRU_ERR_NO_MEMORY; s++) CHECK(strlen(ffru_status_message((ffru_status)s)) > 0);
  for (int r = 0; r <= FFRU_CHECK_ITEM_MISPLACED; r++) CHECK(strlen(ffru_check_message((ffru_check_result)r)) > 0);
}

int main(void) {
  test_validation();
  test_derived_parameters();
  test_read_write();
  test_events(FFRU_STRATEGY_FFRI_CLOCK, 0);
  test_events(FFRU_STRATEGY_FFRI_D_DRUNKEN, 0);
  test_events(FFRU_STRATEGY_FFRU_CLOCK_ABSOLUTE, 1);
  test_events(FFRU_STRATEGY_FFRU_D_DRUNKEN_ABSOLUTE, 1);
  test_events(FFRU_STRATEGY_FFRU_CLOCK_RELATIVE, 1);
  test_events(FFRU_STRATEGY_FFRU_D_DRUNKEN_RELATIVE, 1);
  test_sizes(1, 1);
  test_sizes(5, 3);
  test_sizes(32, 200);
  test_names();
  TEST_SUMMARY("test_api");
}
