# Ground truth

`tests/golden/expected.txt` was produced by running the **original**
dissertation code, unmodified, under `gt_driver.c` in this directory.  The
driver includes the original `memo.c` textually (its state is in file-scope
globals), replays the workloads from `tests/support/workload.h`, and prints the
digest defined in `tests/support/digest.h`.  `tests/test_golden.c` computes the
same digest for this library.

You only need this directory to regenerate or extend the golden data.  It
requires the original `memoization` and `hashing` repositories checked out side
by side (memo.c includes `../hashing/*.h`).

## Building the driver

```sh
ORIG=/path/to/dev            # contains memoization/ and hashing/
cc -O2 -w -DMEMO_C_PATH="\"$ORIG/memoization/memo.c\"" \
   tools/ground_truth/gt_driver.c \
   $ORIG/hashing/MurmurHash32.c $ORIG/hashing/MurmurHash64A.c -lm -o gt_driver
```

Add `-DCAREFUL` to switch on the original's own consistency checks.

## Running one case

A line of `expected.txt` reads

```
name strategy cuckoo_k capacity K D a key_length value_length hash workload seed universe ops digest hits evictions
```

and corresponds to (using the original's strategy names, `nru_*` / `nri_*`):

```sh
./gt_driver --mbt_execution_trace_fname trace.log \
  --memo_caching_strategy nru_d_drunken_absolute --memo_hashing_algorithm murmurhash64a \
  --memo_cuckoo_k 2 --memo_cache_size 128 \
  --memo_k_timestamps 8 --memo_d_recent_timestamps 2 \
  --memo_a_items_per_timestamp_factor 0.2 \
  --memo_key_length 8 --memo_value_length 8 \
  --wl_kind 0 --wl_seed 1015 --wl_universe 32 --wl_ops 3000 \
  --gt_out result.txt
```

`result.txt` then holds `digest hits=... evictions=...`.

To find where two runs diverge, add `--gt_dump old.txt` here and run
`build/test_golden tests/golden/expected.txt --dump <name> > new.txt`; both
print one line per operation and per event in the same format, so `diff` shows
the first difference.

Passing `--memo_cache_eviction_log_fname <file>` leaves the original's own
event logger in place and writes its text log; events are then not part of the
digest.
