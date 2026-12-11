.PHONY: dsl-parser-build dsl-parser-test dsl-parser-sanitize dsl-parser-baseline-compare dsl-parser-baseline-bench dsl-parser-parse dsl-parser-bench dsl-parser-bench-generated rules-jit-build rules-jit-test rules-jit-bench rules-jit-mlir-validate rules-jit-jit rules-jit-sanitize lsm-kv-build lsm-kv-test lsm-kv-sanitize lsm-kv-simulate simt-cc-build simt-cc-test simt-cc-run simt-cc-fuzz

dsl-parser-build:
	cmake -S dsl-parser -B dsl-parser/build -DCMAKE_BUILD_TYPE=Release
	cmake --build dsl-parser/build --parallel

dsl-parser-test: dsl-parser-build
	ctest --test-dir dsl-parser/build --output-on-failure

dsl-parser-sanitize:
	cmake -S dsl-parser -B dsl-parser/build-sanitize -DCMAKE_BUILD_TYPE=Debug -DENABLE_SANITIZERS=ON
	cmake --build dsl-parser/build-sanitize --parallel
	ctest --test-dir dsl-parser/build-sanitize --output-on-failure

dsl-parser-baseline-compare: dsl-parser-build
	cargo build --release --manifest-path dsl-parser/baselines/rust_lexer/Cargo.toml --offline
	python3 dsl-parser/scripts/compare_baselines.py \
		dsl-parser/build/flex_bison_baseline \
		dsl-parser/baselines/rust_lexer/target/release/rust_lexer_baseline \
		dsl-parser/testdata/t0_valid.dsl
	python3 dsl-parser/scripts/compare_baselines.py \
		dsl-parser/build/flex_bison_baseline \
		dsl-parser/baselines/rust_lexer/target/release/rust_lexer_baseline \
		dsl-parser/testdata/t0_invalid.dsl

dsl-parser-baseline-bench: dsl-parser-baseline-compare
	python3 dsl-parser/scripts/bench_external.py --runs "$(or $(RUNS),30)" \
		--input dsl-parser/testdata/t0_valid.dsl \
		--flex-bison dsl-parser/build/flex_bison_baseline \
		--rust dsl-parser/baselines/rust_lexer/target/release/rust_lexer_baseline \
		--output dsl-parser/results/t1_mac_external_baselines.json
	python3 dsl-parser/scripts/plot_bench.py dsl-parser/results/t1_mac_external_baselines.json dsl-parser/results/t1_mac_external_baselines.svg

dsl-parser-parse: dsl-parser-build
	@test -n "$(FILE)" || (echo "usage: make dsl-parser-parse FILE=path"; exit 2)
	dsl-parser/build/parser_cli "$(FILE)"

dsl-parser-bench: dsl-parser-build
	dsl-parser/build/parser_bench --runs "$(or $(RUNS),30)" --scale "$(or $(SCALE),1000)" --input dsl-parser/testdata/t0_valid.dsl --output dsl-parser/results/t1_mac_bench.json
	python3 dsl-parser/scripts/plot_bench.py dsl-parser/results/t1_mac_bench.json dsl-parser/results/t1_mac_bench.svg

dsl-parser-bench-generated: dsl-parser-build
	dsl-parser/build/parser_bench --runs "$(or $(RUNS),30)" --generated-lines "$(or $(LINES),10000)" --seed "$(or $(SEED),2135587861)" --input dsl-parser/testdata/t0_valid.dsl --output dsl-parser/results/t1_mac_generated_bench.json
	python3 dsl-parser/scripts/plot_bench.py dsl-parser/results/t1_mac_generated_bench.json dsl-parser/results/t1_mac_generated_bench.svg

rules-jit-build:
	cmake -S rules-jit -B rules-jit/build -DCMAKE_BUILD_TYPE=Release
	cmake --build rules-jit/build --parallel

rules-jit-test: rules-jit-build
	ctest --test-dir rules-jit/build --output-on-failure

rules-jit-bench: rules-jit-build
	cmake -E make_directory rules-jit/results
	rules-jit/build/rules_bench "$(or $(EVENTS),100000)" "$(or $(RUNS),30)" "$(or $(SEED),2135587861)" rules-jit/results/t1_mac_rules_bench.json

rules-jit-mlir-validate: rules-jit-build
	cmake -E make_directory rules-jit/results
	rules-jit/build/rules_cli rules-jit/testdata/t0_rules.dsl --emit-mlir > rules-jit/results/t0_rules.mlir
	rules-jit/build/rules_mlir_validate rules-jit/results/t0_rules.mlir

rules-jit-jit: rules-jit-mlir-validate
	@test "$$(rules-jit/build/rules_jit rules-jit/results/t0_rules.mlir 150 2 662342539151637017 0 0)" = "2"
	@test "$$(rules-jit/build/rules_jit rules-jit/results/t0_rules.mlir 50 10 0 0 0)" = "1"
	@test "$$(rules-jit/build/rules_jit rules-jit/results/t0_rules.mlir 50 2 0 5561890133762902232 0)" = "0"

rules-jit-sanitize:
	cmake -S rules-jit -B rules-jit/build-sanitize -DCMAKE_BUILD_TYPE=Debug -DENABLE_SANITIZERS=ON
	cmake --build rules-jit/build-sanitize --parallel
	ctest --test-dir rules-jit/build-sanitize --output-on-failure

lsm-kv-build:
	cmake -S lsm-kv -B lsm-kv/build -DCMAKE_BUILD_TYPE=Release
	cmake --build lsm-kv/build --parallel

lsm-kv-test: lsm-kv-build
	ctest --test-dir lsm-kv/build --output-on-failure

lsm-kv-sanitize:
	cmake -S lsm-kv -B lsm-kv/build-sanitize -DCMAKE_BUILD_TYPE=Debug -DENABLE_SANITIZERS=ON
	cmake --build lsm-kv/build-sanitize --parallel
	ctest --test-dir lsm-kv/build-sanitize --output-on-failure

lsm-kv-simulate: lsm-kv-build
	lsm-kv/build/lsm_sim "$(or $(OPS),100000)" "$(or $(SEED),2135587861)"

simt-cc-build:
	cmake -S simt-cc -B simt-cc/build-release -DCMAKE_BUILD_TYPE=Release -DSIMT_SANITIZERS=OFF
	cmake --build simt-cc/build-release --parallel

simt-cc-test: simt-cc-build
	ctest --test-dir simt-cc/build-release --output-on-failure

simt-cc-run: simt-cc-build
	simt-cc/build-release/simt_cc

simt-cc-fuzz: simt-cc-build
	simt-cc/build-release/simt_cc --fuzz "$(or $(KERNELS),10000)" --seed "$(or $(SEED),42)"
