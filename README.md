#### archival26

Systems and compiler components in C++20.

- `dsl-parser`: Line-oriented DSL parser, canonical printer, and parallel chunked parser.
- `rules-jit`: Typed event rules compiler with tree evaluator, bytecode VM, and MLIR/LLVM ORC JIT.
- `lsm-kv`: Volatile in-memory LSM key-value store with memtable, sorted runs, tombstones, and compaction.
- `simt-cc`: SIMT compiler backend and cycle-accurate 4-lane warp simulator.

#### Build and test

```sh
make dsl-parser-test
make rules-jit-test
make lsm-kv-test
make simt-cc-test
```
