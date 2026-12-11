#### simt-cc

C++20 SIMT compiler backend and cycle-accurate 4-lane warp simulator (`R0-R3`, scratchpad spilling, latency scoreboard).

Lowers 3-address SSA IR through:
- Single-use `MUL + ADD -> FMA` instruction selection
- Dependency-DAG list scheduling (`CriticalPath` and `PressureAware`)
- Linear scan register allocation over `R0-R3` with spill-and-reallocate rewriting
- Structural pass verification and 4-lane differential fuzzing

#### Build and run

```sh
# Release (-O3, no sanitizers)
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DSIMT_SANITIZERS=OFF
cmake --build build-release --parallel
./build-release/simt_cc
./build-release/simt_cc --fuzz 10000 --seed 42
ctest --test-dir build-release --output-on-failure

# Debug + ASan/UBSan
cmake -S . -B build-debug -DCMAKE_BUILD_TYPE=Debug -DSIMT_SANITIZERS=ON
cmake --build build-debug --parallel
ctest --test-dir build-debug --output-on-failure
```

#### Results (R0-R3, 4-lane SIMT)

Apple Silicon arm64, AppleClang 21.0.0 (`-Wall -Wextra -Wpedantic -Werror`).

| Workload | No-Opt + LinScan | CritPath + LinScan | PressAware + LinScan (Opt) | Optimized Verdict |
|---|---:|---:|---:|---|
| `unrolled_gemv4` | 52 cycles (0 spills) | 67 cycles (4 spills) | 38 cycles (0 spills, 3 FMAs) | Good: 26.9% fewer cycles (1.37x faster) |
| `predicated_axpy` | 15 cycles (8 insts) | 15 cycles (7 insts) | 15 cycles (7 insts, 1 FMA) | Neutral on cycles (0.0%), good on size (-1 inst) |
| `high_pressure_mlp` | 69 cycles (3 spills) | 76 cycles (4 spills) | 70 cycles (3 spills, 2 FMAs) | Bad: 1.4% slower (+1 cycle regression) |
| 10k-kernel fuzz (`--seed 42`) | 1,488,998 cycles | 1,553,546 cycles | 1,354,893 cycles | Good: 9.0% fewer cycles (1.10x faster) |

#### Failures and fixes

- `CritPath` list scheduling regressed badly under `R0-R3` (+28.8% on `unrolled_gemv4`, +4.3% on 10k fuzz) because hoisting 10-cycle `LD_GLOBAL` ops exceeded the 4-register budget and forced spill stalls. Resolving this with `PressAware` (throttling live pressure at 4 registers) cut cycles by 26.9% on `unrolled_gemv4` and 9.0% across 10k kernels.
- `predicated_axpy` is latency-bound on a single chain: fusing `MUL(1) + ADD(1)` into `FMA(2)` removes 1 instruction without changing the 2-cycle critical path.
- `high_pressure_mlp` still regresses by +1 cycle (69 -> 70) in the optimized path because the input IR overlaps all 6 loads upfront and there is no post-RA scheduler to hoist 4-cycle `SPILL_LOAD` ops above independent ALU ops. Adding a post-RA scheduling pass would fix this.

Differential fuzzing (`--fuzz 10000 --seed 42`): 10,000/10,000 kernels bit-identical across all 4 lanes in 446.1 ms (`-O3`) and 13.42 s (ASan + UBSan) with zero violations.

#### Trace

```text
$ ./build-release/simt_cc --fuzz 10000 --seed 42
FUZZ PASS: 10000/10000 random SSA kernels bit-identical across all 4 lanes (seed=42, FMAs fused=3543, spills=235225)
Aggregate cycles (R0-R3): No-Opt=1488998, CritPath=1553546 (+4.3%), PressAware=1354893 (-9.0%)
Elapsed: 446.1 ms

--- Side-by-Side: predicated_axpy (No-Opt vs PressAware + LinScan) ---
 0: LD_GLOBAL R0, [0]                |  0: LD_GLOBAL R0, [0]
 1: CONST R1, #3                     |  1: LD_GLOBAL R1, [4]
 2: LD_GLOBAL R2, [4]                |  2: CONST R2, #3
 3: SET_PRED R0 > #0                 |  3: SET_PRED R0 > #0
 4: MUL R0, R0, R1                   |  4: FMA R0, R0, R2, R1
 5: ADD R0, R0, R2                   |  5: ST_GLOBAL R0, [8]
 6: ST_GLOBAL R0, [8]                |  6: RESET_PRED
 7: RESET_PRED                       |
```
