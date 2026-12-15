# ffru-cache

A C library implementing **Far From Recently Used (FFRU)** and **Far From
Recently Inserted (FFRI)** caching on top of cuckoo hashing.

FFRU was introduced in Benjamin Garrett's PhD dissertation (Temple University,
2021; advisor Richard Beigel).  This repository is a clean extraction of the
dissertation's implementation, and is tested to behave identically to it
(see [Relationship to the original code](#relationship-to-the-original-code)).

## The idea

A cache is a fixed table of `N` slots.  Each slot stores a key, a value and a
one-byte timestamp.  Keys are located with k-ary cuckoo hashing, so a lookup
probes at most `k` slots.

Time is divided into `K` timestamps.  New items receive the current timestamp,
and the cache moves on to another timestamp once the current one holds
`floor(a * N)` items.  An item whose timestamp is no longer *recent* is
**expired**.  Expired items are not removed eagerly: an insertion may simply
take the slot of an expired item, and that is the eviction.  The victim is
therefore determined by where keys hash, at no extra cost in time or space.

* **FFRI** stamps an item when it is inserted.
* **FFRU** also re-stamps an item when it is read.
* **FFRH** (Far From Recently Handled) is the name used in the code for the
  machinery the two share.

Two rules decide which timestamps are recent:

* **Clock**: timestamps are used in cyclic order, and the one that follows the
  current timestamp is the expired one.
* **D-drunken**: a queue holds the `D` most recently used timestamps; every
  other timestamp is expired, and the next timestamp to use is the least
  populated expired one.

For FFRU a read either always refreshes the item (**absolute**) or leaves it
alone when it already carries one of the `E` most recent timestamps
(**relative**).  That gives six strategies:

| Strategy name | Refreshed by | Expiry | Read refresh |
|---|---|---|---|
| `ffri_clock` | insertion | clock | none |
| `ffri_d_drunken` | insertion | D-drunken | none |
| `ffru_clock_absolute` | insertion, read | clock | always |
| `ffru_d_drunken_absolute` | insertion, read | D-drunken | always |
| `ffru_clock_relative` | insertion, read | clock | unless very recent |
| `ffru_d_drunken_relative` | insertion, read | D-drunken | unless very recent |

## Building

Requires a C11 compiler and `make`.  There are no other dependencies.

```sh
make                    # build/libffru.a
make test               # run the test suite
make test SANITIZE=1    # the same under AddressSanitizer and UBSan
make example            # build/memo_fibonacci
```

## Usage

```c
#include "ffru/ffru.h"

ffru_config config = {0};
config.strategy = FFRU_STRATEGY_FFRU_D_DRUNKEN_ABSOLUTE;
config.key_length = sizeof(uint64_t);
config.value_length = sizeof(uint64_t);
config.capacity = 1024;              /* N: 4 * cuckoo_k * 2^n slots */
config.cuckoo_k = 2;                 /* 2, 3 or 4 hash functions    */
config.k_timestamps = 8;             /* K                           */
config.d_recent_timestamps = 2;      /* D                           */
config.a_items_per_timestamp = 0.2;  /* a, with 1/K < a < 1/D       */

ffru_cache *cache;
ffru_status status = ffru_cache_create(&config, &cache);
if (status != FFRU_OK) { /* ffru_status_message(status) explains */ }

uint64_t key = 42, value;
if (!ffru_cache_get(cache, &key, &value)) {   /* miss */
  value = expensive_computation(key);
  ffru_cache_add(cache, &key, &value);
}

ffru_cache_destroy(cache);
```

`examples/memo_fibonacci.c` is a complete program.

### Things to know

* **Adding a cached key is refused.**  `ffru_cache_add` returns `false` (and
  `ffru_cache_write` returns `NULL`) if the key is already cached.  To change a
  value, write through the pointer `ffru_cache_read` returns.
* **Value pointers are unaligned and short-lived.**  `ffru_cache_read` and
  `ffru_cache_write` point into the table.  Use `memcpy`, not a cast to a wider
  type, and do not keep the pointer across another write.  `ffru_cache_get` and
  `ffru_cache_add` copy and avoid both issues.
* **Capacity counts slots, not items.**  The number of live items is governed
  by the parameters; see below.
* **There is no deletion** and no resizing.
* **A cache is not thread-safe.**

### Choosing parameters

`ffru_cache_create` enforces

* `cuckoo_k` in {2, 3, 4} and `capacity = 4 * cuckoo_k * 2^n`;
* `2 <= D < K <= 127`;
* `N/K < floor(a * N) < N/D`.

It does **not** check that the cuckoo table can hold the items that are live at
once.  As a guide, k = 2, 3, 4 hash functions sustain load factors of about
0.5, 0.75 and 0.9, while the live items can reach roughly `D * a * N` under
D-drunken and `(K - 1) * a * N` under clock.  Clock therefore needs `a` close
to `1/K` and usually `cuckoo_k = 4`.  If the table is too full for an insertion
to succeed after 100,000 rehashes, the library prints a message and aborts.

### Observing a cache

* `ffru_config.on_event` receives every insertion, FFRU read hit and eviction.
* `ffru_cache_get_stats` returns counters.
* `ffru_cache_load_factor`, `ffru_cache_freshness` (phi) and the other
  accessors in `ffru.h` expose the quantities analysed in the dissertation.
* `ffru/ffru_check.h` offers `ffru_check_invariants`, an O(N) consistency check
  intended for tests and debugging.

## Layout

```
include/ffru/ffru.h         public interface
include/ffru/ffru_check.h   consistency checks (diagnostics)
src/ffru_cache.c            lifecycle, validation, read / write path
src/ffru_cuckoo.c           cuckoo lookup, insertion and rebuild
src/ffrh_timestamps.c       expiry rules, clock advance, refresh on read
src/ffru_check.c            consistency checks
src/ffru_hash.c             MurmurHash2 / MurmurHash64A
tests/                      test programs; tests/support holds shared helpers
tests/golden/               results recorded from the original implementation
tools/ground_truth/         how those results were produced
examples/                   sample program
docs/NOTES.md               differences from, and observations about, the original
```

## Relationship to the original code

The dissertation implementation lives in a separate repository
(`memoization`), where these strategies were called NRU / NRI / NRH.  They were
renamed because "NRU" already denotes a different, well-known algorithm:

| Original | Here |
|---|---|
| NRU (Not Recently Used) | FFRU (Far From Recently Used) |
| NRI (Not Recently Inserted) | FFRI (Far From Recently Inserted) |
| NRH (Not Recently Handled) | FFRH (Far From Recently Handled) |

`tests/test_golden.c` replays 159 configurations covering all six strategies
and checks, after every operation, that the table contents, timestamp
bookkeeping, hash seeds, results and events are identical to the original's.
`docs/NOTES.md` lists what was deliberately left out or changed.

## License

Apache License 2.0; see `LICENSE`.  The MurmurHash functions in
`src/ffru_hash.c` are by Austin Appleby, who placed them in the public domain.
