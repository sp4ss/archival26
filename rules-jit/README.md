#### rules-jit

Compiles typed event rules (via `../dsl-parser`) to a tree evaluator, stack bytecode VM, and optional MLIR/LLVM ORC JIT.

#### Build and run

Requires CMake 3.23+ and a C++20 compiler. Matching LLVM and MLIR development packages are optional and enable `rules_mlir_validate` and `rules_jit`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/rules_bench 100000 30 2135587861 results/t1_mac_rules_bench.json
```

If MLIR/LLVM is installed:

```sh
./build/rules_cli testdata/t0_rules.dsl --emit-mlir > results/t0_rules.mlir
./build/rules_mlir_validate results/t0_rules.mlir
./build/rules_jit results/t0_rules.mlir 150 2 662342539151637017 0 0
```

#### Design

- Rules are type-checked against a fixed event schema before compilation so runtime evaluation never boxes or dynamically types fields.
- Tree evaluator and stack bytecode VM decisions are differentially verified across every event.
- MLIR emission lowers rules to `arith`, `cf`, and `func` dialects to reuse LLVM ORC JIT instead of writing a custom machine-code emitter.

#### Failures and fixes

- The stack bytecode VM is 2.73x slower than the tree evaluator (23.61 ms vs 8.66 ms) on shallow rule trees because switch-dispatch and stack push/pop overhead cost more than direct AST evaluation. A register-based bytecode, computed-goto dispatch, or benchmarking the ORC JIT path directly is needed to beat tree eval.

#### Results

Apple Silicon arm64, AppleClang 21.0.0, LLVM/MLIR 23.1.4, 1 thread, 100,000 events, 30 runs, seed `2135587861`. Peak RSS and p99 were not measured; JIT throughput was not benchmarked.

| Engine | Throughput | p50 / 100k events | p05 | Diff mismatches | Verdict |
|---|---:|---:|---:|---:|---|
| Tree evaluator | 11.55 M events/s | 8.66 ms | 8.43 ms | 0 | Baseline |
| Bytecode VM | 4.24 M events/s | 23.61 ms | 22.17 ms | 0 | Bad: 2.73x slower than tree eval |

The stack bytecode VM is slower than the tree evaluator on shallow rule trees because switch-dispatch and stack push/pop overhead exceeds direct AST evaluation.

#### Trace

```text
$ ./build/rules_cli testdata/t0_rules.dsl --emit-mlir | head -n 12
module {
  func.func @decide(%amount: f64, %risk_score: f64, %country: i64, %merchant_category: i64, %customer_id: i64) -> i32 attributes {llvm.emit_c_interface} {
  %true = arith.constant 1 : i1
  %v0 = arith.constant 100.0 : f64
  %v1 = arith.cmpf ogt, %amount, %v0 : f64
  %v2 = arith.constant 662342539151637017 : i64
  %v3 = arith.cmpi eq, %country, %v2 : i64
  %v4 = arith.constant 652792181150888521 : i64
  %v5 = arith.cmpi eq, %country, %v4 : i64
  %v6 = arith.ori %v3, %v5 : i1
  %v7 = arith.andi %v1, %v6 : i1
  %v8 = arith.constant 7.0 : f64

$ ./build/rules_mlir_validate results/t0_rules.mlir
valid MLIR module: results/t0_rules.mlir

$ ./build/rules_jit results/t0_rules.mlir 150 2 662342539151637017 0 0
2
```
