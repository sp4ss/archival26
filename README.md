#### dsl-parser

C++20 parser and canonical printer for a line-oriented expression language.

#### Build and run

Requires CMake 3.23+ and a C++20 compiler. Flex and Bison are optional and enable the comparison baseline.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/parser_cli testdata/t0_valid.dsl
./build/parser_bench --runs 30 --generated-lines 10000 --seed 2135587861 --input testdata/t0_valid.dsl --output results/t1_mac_generated_bench.json
```

#### Design

- Flat node and child-index arrays avoid per-node pointer chasing and keep AST traversal cache-friendly.
- `parser::parse_parallel` partitions input at newline boundaries and merges ASTs in source order because each line is an independent statement.
- Inputs above the 64 MiB default cap (configurable via `ParseOptions`) are rejected to bound memory.

#### Failures and fixes

- Parallel AST scaling stalled at 1.68x on 4 threads (50,105 heap allocations) because worker threads contend on the global allocator and merge step. Switching to a per-worker arena/bump allocator would fix this without changing the grammar.
- When only syntax validation is needed, `tokens_only` skips AST construction altogether, cutting allocations to 0 (5.88x faster than `reference_ast`).

#### Results

Apple Silicon arm64, AppleClang 21.0.0, 30 timed runs (3 warmups), 10,000 generated lines (419,968 bytes), seed `2135587861`. Peak RSS and p99 were not measured.

| Path | Throughput | p50 | p95 | Allocations | Verdict |
|---|---:|---:|---:|---:|---|
| `line_scan` | 36,257 MB/s | 11.6 us | 11.7 us | 0 | Baseline scan |
| `tokens_only` (1 thread) | 1,328 MB/s | 0.316 ms | 0.329 ms | 0 | Good: 5.88x faster than `reference_ast`, 0 allocs |
| `tokenize_reference` (1 thread) | 557 MB/s | 0.754 ms | 0.779 ms | 1 | Baseline tokenizer |
| `reference_ast` (1 thread) | 226 MB/s | 1.860 ms | 1.898 ms | 50,072 | Baseline AST |
| `parallel_ast_4` (4 threads) | 379 MB/s | 1.109 ms | 1.589 ms | 50,105 | Good: 1.68x faster than 1 thread, limited by allocs |

#### Trace

```text
$ ./build/parser_cli testdata/t0_valid.dsl
allow ((amount > 100) and (country in ["US", "CA"]));
review not (risk.score >= 7);
block (merchant.category in ["adult", "gambling"]);
allow (customer.id = "cus_123");
review ((amount <= 0.01) or (country = "GB"));

$ ./build/parser_bench --runs 30 --generated-lines 10000 --seed 2135587861 --input testdata/t0_valid.dsl --output results/t1_mac_generated_bench.json
line_scan median_ns=11583 p05_ns=11541 p95_ns=11667 allocations=0 MB/s=36257.3
tokenize_reference median_ns=753792 p05_ns=744000 p95_ns=778916 allocations=1 MB/s=557.14
tokens_only median_ns=316333 p05_ns=316083 p95_ns=329167 allocations=0 MB/s=1327.61
reference_ast median_ns=1.86008e+06 p05_ns=1.83404e+06 p95_ns=1.89788e+06 allocations=50072 MB/s=225.779
parallel_ast_4 median_ns=1.10862e+06 p05_ns=1.04212e+06 p95_ns=1.58858e+06 allocations=50105 MB/s=378.819
```
