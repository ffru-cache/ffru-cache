# Notes on the extraction from the original implementation

The original (`memoization/memo.c`, strategies `nri_*` and `nru_*`) is the
ground truth for behaviour.  This file records how the library relates to it.

## Renames

| Original | Library |
|---|---|
| `nru_*`, `NRU_*`, `struct nru_t` | `ffru_*`, `FFRU_*`; shared state lives in `struct ffru_cache` |
| `nri_*`, `NRI_*` | `ffri_*`, `FFRI_*` |
| `nrh` (`calculate_nrh_table_size`) | `ffrh_*` (shared timestamp code, `src/ffrh_timestamps.c`) |
| strategy strings `nru_clock_absolute`, ... | `ffru_clock_absolute`, ... |

## Left out

* The other strategies: `non_memo`, `linear_probe_hashing`,
  `linear_probe_with_deletions`, `lru`, and plain `cuckoo_hashing` as a
  strategy of its own.  Cuckoo hashing itself is kept, since FFRU is built on it.
* Command-line parsing (`init_memo(argc, argv)`), the mandatory execution-trace
  file and all other file logging.  Configuration is a struct; observation is
  the `on_event` callback.
* The `view_*` / `log_*` printing functions and the `memo_long_int` wrapper.
* `cache_delete` (it was disabled for these strategies) and `contains` (it was
  a stub; the library provides a working `ffru_cache_contains`).
* Resizing through `reset_cache(new_size)`.  The original changed the capacity
  without re-deriving the cuckoo layout and left the per-timestamp counters
  stale.  `ffru_cache_clear` empties the cache at its current size instead and
  is new behaviour, not checked against the original.
* `update_max_alpha` / `get_max_alpha`: callers can track the maximum of
  `ffru_cache_load_factor` themselves.

## Changed on purpose

* **No global state.**  Everything is in a `ffru_cache` object, so several
  caches can coexist.
* **The 19 function pointers are gone.**  A strategy is two small enums (expiry
  rule, read mode) switched on in `src/ffrh_timestamps.c`.
* **Self-checks moved out.**  The `test_check_*` functions and `#ifdef CAREFUL`
  blocks became `ffru_check_invariants` (`src/ffru_check.c`) and the model in
  `tests/test_invariants.c`.  The cache never runs them itself.
* **Stricter parameter validation.**  The original's final check was written as
  a chained comparison, `!((N/K < aN) < N/D)`, which C evaluates as
  `(0 or 1) < N/D` and so almost never fires.  The library enforces the
  intended `N/K < floor(a N) < N/D`.  All 27 otherwise-valid test
  configurations that this rejects have `K * floor(a N) <= N`; on 20 of them
  the original's own `CAREFUL` checks fail ("All timestamp counts are at
  max_items_per_timestamp").  They are listed in `tests/golden/rejected.txt`.
* **K is limited to 127.**  The original accepted up to 255 but stored K and
  the current time in signed 8-bit fields.
* **Keys shorter than 4 bytes are allowed.**  The original exited on them
  because its logging built an integer from the first four key bytes.
* **Errors are returned** from `ffru_cache_create` rather than calling `exit`.
  The one remaining fatal condition is an insertion that still fails after
  100,000 rehashes (the original's limit); the library then calls `abort`.
* **Hashing reads keys with `memcpy`**, which is defined for unaligned keys and
  yields the same values (`tests/test_hash.c`).

## Kept exactly, though it may be unintended

These are reproduced so that behaviour matches the original bit for bit.  Each
is a candidate for a deliberate decision later.

1. **`most_recently_accessed` under clock wraps to K, not K - 1**
   (`ffru_clock_relative` only).  When counting back from the current timestamp
   passes 0 it continues from K, a timestamp no item carries, so the "E most
   recent timestamps" are in effect cut short at the wrap.
2. **A read hit on an expired item revives it.**  Lookups do not test expiry,
   so an expired item that has not yet been overwritten is still found, and
   under FFRU it is re-stamped as current.
3. **Reading a still-recent item re-stamps one expired item elsewhere.**  The
   timestamp the item leaves is given to the next expired item found by a
   linear scan from its slot (O(N) in the worst case), which keeps that
   timestamp's count unchanged but also makes that expired item recent again.
4. **Writing an existing key is refused** rather than treated as an update.
5. **Rebuilds are recursive.**  A failed insertion during a rebuild starts a
   nested rebuild; depth is bounded only by the 100,000-rehash limit.
6. **Hash seeds are fixed** (1234567 .. 1234570, each advanced by `cuckoo_k` on
   every rebuild), so a given sequence of operations is fully deterministic.

## Value alignment

Slots are `key_length + value_length + 1` bytes, so value pointers are not
aligned.  The original's `memo_long_int` wrapper cast them to `int64_t *`,
which is undefined behaviour in C (and traps on some architectures).  Use
`ffru_cache_get` / `ffru_cache_add`, or `memcpy` with the pointer interface.
