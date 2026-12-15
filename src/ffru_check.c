/* Consistency checks; see include/ffru/ffru_check.h. */
#include "ffru/ffru_check.h"

#include <stdlib.h>
#include <string.h>

#include "ffru_internal.h"

static bool timestamp_counts_accurate(const ffru_cache *c) {
  int64_t *actual = calloc((size_t)c->k_timestamps, sizeof *actual);
  if (actual == NULL) return true; /* cannot tell */
  bool accurate = true;
  for (int64_t pos = 0; pos < c->capacity; pos++) {
    if (!ffru_slot_occupied(c, pos)) continue;
    int timestamp = *ffru_slot_timestamp(c, pos);
    if (timestamp >= c->k_timestamps) accurate = false;
    else actual[timestamp]++;
  }
  for (int g = 0; g < c->k_timestamps; g++) {
    if (actual[g] != c->timestamp_count[g]) accurate = false;
  }
  free(actual);
  return accurate;
}

static bool recent_timestamps_distinct(const ffru_cache *c) {
  for (int g = 0; g < c->d_recent_timestamps; g++) {
    for (int h = g + 1; h < c->d_recent_timestamps; h++) {
      if (c->recent_timestamp[g] == c->recent_timestamp[h]) return false;
    }
  }
  return true;
}

static bool some_timestamp_has_room(const ffru_cache *c) {
  for (int g = 0; g < c->k_timestamps; g++) {
    if (c->timestamp_count[g] < c->max_items_per_timestamp) return true;
  }
  return false;
}

static bool items_in_their_slots(const ffru_cache *c) {
  for (int64_t pos = 0; pos < c->capacity; pos++) {
    if (!ffru_slot_occupied(c, pos)) continue;
    bool found = false;
    for (int g = 0; g < c->cuckoo_k; g++) {
      if (ffru_cuckoo_position(c, ffru_slot_key(c, pos), g) == pos) found = true;
    }
    if (!found) return false;
  }
  return true;
}

ffru_check_result ffru_check_invariants(const ffru_cache *c) {
  if (c->time < 0 || c->time >= c->k_timestamps) return FFRU_CHECK_CURRENT_TIME_INVALID;
  for (int g = 0; g < c->k_timestamps; g++) {
    if (c->timestamp_count[g] < 0) return FFRU_CHECK_NEGATIVE_TIMESTAMP_COUNT;
  }
  if (!timestamp_counts_accurate(c)) return FFRU_CHECK_TIMESTAMP_COUNTS_INACCURATE;
  if (c->expiry == FFRH_D_DRUNKEN && !recent_timestamps_distinct(c)) {
    return FFRU_CHECK_RECENT_TIMESTAMPS_DUPLICATED;
  }
  if (c->timestamp_count[c->time] > c->max_items_per_timestamp) {
    return FFRU_CHECK_MAX_ITEMS_PER_TIMESTAMP_EXCEEDED;
  }
  if (!some_timestamp_has_room(c)) return FFRU_CHECK_ALL_TIMESTAMPS_FULL;
  if (!items_in_their_slots(c)) return FFRU_CHECK_ITEM_MISPLACED;
  return FFRU_CHECK_OK;
}

const char *ffru_check_message(ffru_check_result result) {
  switch (result) {
    case FFRU_CHECK_OK: return "ok";
    case FFRU_CHECK_TIMESTAMP_COUNTS_INACCURATE: return "timestamp counts disagree with the table";
    case FFRU_CHECK_RECENT_TIMESTAMPS_DUPLICATED: return "recent timestamps contain duplicates";
    case FFRU_CHECK_MAX_ITEMS_PER_TIMESTAMP_EXCEEDED: return "current timestamp exceeds its item limit";
    case FFRU_CHECK_NEGATIVE_TIMESTAMP_COUNT: return "a timestamp has a negative count";
    case FFRU_CHECK_ALL_TIMESTAMPS_FULL: return "all timestamps are at their item limit";
    case FFRU_CHECK_CURRENT_TIME_INVALID: return "current timestamp is out of range";
    case FFRU_CHECK_ITEM_MISPLACED: return "an item is stored in a slot its hashes do not name";
  }
  return "unknown check result";
}
