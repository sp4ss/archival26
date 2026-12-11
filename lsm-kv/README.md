#### lsm-kv

Volatile in-memory ordered key-value store with bounded memtable, immutable sorted runs, tombstones, and full compaction.

#### Build and run

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/lsm_sim 100000 2135587861
```

#### Design

- Writes enter a sorted memtable and flush to immutable sorted runs at capacity to keep writes sequential in memory.
- Reads preserve newest-version precedence; tombstones stay visible through compaction so deleted keys do not reappear from older runs.
- Shared locks allow concurrent reads; writes and compaction take an exclusive lock.
- Automatic full compaction triggers when the run count reaches 4 to bound read amplification.
- Process-local and volatile: no WAL, crash recovery, SSTable files, or snapshots.

#### Failures and fixes

- Correctness matches `std::map` across all tested workloads (100k and 1M ops).
- No failure point was reached, though `lsm_sim` only checks functional equivalence and does not measure tail latency or peak RSS. Adding a timed benchmark harness is the next step for performance tuning.

#### Results

`lsm_sim` verifies visible state against `std::map` on seeded put/delete workloads. It checks correctness only and does not measure latency or peak memory.

| Operations | Seed | Flushes | Compactions | Model match |
|---:|---:|---:|---:|---|
| 100,000 | 2135587861 | 1,513 | 1,511 | Pass (`true`) |
| 1,000,000 | 2135587861 | 15,127 | 15,126 | Pass (`true`) |

#### Trace

```text
$ ./build/lsm_sim 100000 2135587861
seed=2135587861 operations=100000 flushes=1513 compactions=1511 model_match=true

$ ./build/lsm_sim 1000000 2135587861
seed=2135587861 operations=1000000 flushes=15127 compactions=15126 model_match=true
```
