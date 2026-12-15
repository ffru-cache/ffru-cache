/*
 * FFRH (Far From Recently Handled): the timestamp machinery shared by FFRI
 * and FFRU.  Decides which slots an insertion may take, which items have
 * expired, when the current timestamp changes, and how a read refreshes an
 * item.
 */
#include "ffru_internal.h"

static bool is_recent_timestamp(const ffru_cache *c, int timestamp) {
  for (int g = 0; g < c->d_recent_timestamps; g++) {
    if (timestamp == c->recent_timestamp[g]) return true;
  }
  return false;
}

/* CLOCK: the one expired timestamp is the next one in cyclic order. */
static int clock_expired_timestamp(const ffru_cache *c) {
  return (c->time + 1) % c->k_timestamps;
}

/* May an insertion store an item in this slot? */
bool ffrh_slot_available(const ffru_cache *c, int64_t pos) {
  int timestamp = *ffru_slot_timestamp(c, pos);
  if (timestamp == FFRU_SLOT_EMPTY || timestamp == FFRU_SLOT_DELETED) return true;
  if (c->expiry == FFRH_CLOCK) return timestamp == clock_expired_timestamp(c);
  return !is_recent_timestamp(c, timestamp);
}

/* Does this slot hold an item whose timestamp has expired? */
bool ffrh_slot_expired(const ffru_cache *c, int64_t pos) {
  int timestamp = *ffru_slot_timestamp(c, pos);
  if (c->expiry == FFRH_CLOCK) return timestamp == clock_expired_timestamp(c);
  if (timestamp == FFRU_SLOT_EMPTY || timestamp == FFRU_SLOT_DELETED) return false;
  return !is_recent_timestamp(c, timestamp);
}

void ffrh_evict(ffru_cache *c, int64_t pos) {
  unsigned char *timestamp = ffru_slot_timestamp(c, pos);
  c->stats.evictions++;
  ffru_emit(c, FFRU_EVENT_EVICTION, ffru_slot_key(c, pos), -1);
  c->timestamp_count[*timestamp]--;
  *timestamp = FFRU_SLOT_DELETED;
}

/* Moves on to a new timestamp once the current one holds floor(a N) items. */
void ffrh_advance_time_if_full(ffru_cache *c) {
  if (c->timestamp_count[c->time] < c->max_items_per_timestamp) return;

  if (c->expiry == FFRH_CLOCK) {
    c->time = (c->time + 1) % c->k_timestamps;
    return;
  }

  /* D_DRUNKEN: take the least populated timestamp that is not recent (the
     lowest-numbered one on a tie) and let it replace the oldest entry of the
     queue of recent timestamps. */
  int64_t min = -1;
  int new_time = -1;
  for (int g = 0; g < c->k_timestamps; g++) {
    if (is_recent_timestamp(c, g)) continue;
    if (min == -1 || c->timestamp_count[g] < min) {
      new_time = g;
      min = c->timestamp_count[g];
    }
  }
  c->time = new_time;
  c->queue_head = (c->queue_head + c->d_recent_timestamps - 1) % c->d_recent_timestamps;
  c->recent_timestamp[c->queue_head] = new_time;
}

static bool recently_accessed(const ffru_cache *c, int64_t pos) {
  int timestamp = *ffru_slot_timestamp(c, pos);
  if (c->expiry == FFRH_CLOCK) return timestamp != clock_expired_timestamp(c);
  return is_recent_timestamp(c, timestamp);
}

/* RELATIVE only: does the item carry one of the E most recent timestamps? */
static bool most_recently_accessed(const ffru_cache *c, int64_t pos) {
  int timestamp = *ffru_slot_timestamp(c, pos);
  if (c->expiry == FFRH_CLOCK) {
    int recent = c->time;
    for (int g = 0; g < c->e_most_recent_timestamps; g++) {
      if (timestamp == recent) return true;
      recent--;
      /* Kept exactly as in the original implementation, which wraps to K
         rather than K - 1.  No item ever carries timestamp K, so after a wrap
         the remaining iterations match nothing.  See docs/NOTES.md. */
      if (recent < 0) recent = c->k_timestamps;
    }
    return false;
  }
  int head = c->queue_head;
  for (int g = 0; g < c->e_most_recent_timestamps; g++) {
    if (timestamp == c->recent_timestamp[head]) return true;
    head = (head + 1) % c->d_recent_timestamps;
  }
  return false;
}

/*
 * FFRU: a read moves the item to the current timestamp.  If the item was still
 * recent, the timestamp it leaves is handed to the next expired item found by
 * scanning forward from its slot, so that timestamp keeps its item count.
 */
void ffrh_refresh_on_read(ffru_cache *c, int64_t pos) {
  if (c->read_mode == FFRH_READ_IGNORED) return;

  ffru_emit(c, FFRU_EVENT_USAGE, ffru_slot_key(c, pos), -1);
  if (c->read_mode == FFRH_READ_RELATIVE && most_recently_accessed(c, pos)) return;

  unsigned char *timestamp = ffru_slot_timestamp(c, pos);
  if (recently_accessed(c, pos)) {
    int64_t g = (pos + 1) % c->capacity;
    while (!ffrh_slot_expired(c, g) && g != pos) {
      g = (g + 1) % c->capacity;
    }
    unsigned char *other = ffru_slot_timestamp(c, g);
    c->timestamp_count[*other]--;
    *other = *timestamp;
  } else {
    c->timestamp_count[*timestamp]--;
  }
  *timestamp = (unsigned char)c->time;
  c->timestamp_count[c->time]++;
  ffrh_advance_time_if_full(c);
}
