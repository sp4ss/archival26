#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "simt/passes.hpp"

namespace {

using simt::Opcode;
using simt::PredCmp;
using simt::Program;
using simt::SchedMode;
using simt::SimResult;

struct Builder {
  Program prog;

  explicit Builder(std::string name) { prog.name = std::move(name); }

  int EmitConst(int32_t imm) {
    const int d = prog.num_vregs++;
    prog.insts.push_back({Opcode::kConst, d, {simt::kNoReg, simt::kNoReg, simt::kNoReg}, 0, imm});
    return d;
  }

  int EmitLd(int32_t addr) {
    const int d = prog.num_vregs++;
    prog.insts.push_back({Opcode::kLdGlobal, d, {simt::kNoReg, simt::kNoReg, simt::kNoReg}, 0, addr});
    return d;
  }

  void EmitSt(int32_t addr, int src) {
    prog.insts.push_back({Opcode::kStGlobal, simt::kNoReg, {src, simt::kNoReg, simt::kNoReg}, 1, addr});
  }

  int EmitBin(Opcode op, int a, int b) {
    const int d = prog.num_vregs++;
    prog.insts.push_back({op, d, {a, b, simt::kNoReg}, 2, 0});
    return d;
  }

  void EmitPred(int src, PredCmp cmp, int32_t imm) {
    prog.insts.push_back({Opcode::kSetPred, simt::kNoReg, {src, simt::kNoReg, simt::kNoReg}, 1, imm, cmp});
  }

  void EmitResetPred() {
    prog.insts.push_back({Opcode::kResetPred, simt::kNoReg, {simt::kNoReg, simt::kNoReg, simt::kNoReg}, 0, 0});
  }
};

struct KernelCase {
  Program ssa;
  std::vector<int32_t> init_mem;
  int32_t out_addr = 0;
};

KernelCase MakePredicatedAxpy() {
  // if (A[i] > 0) C[i] = A[i] * 3 + B[i]
  Builder b("predicated_axpy");
  const int a = b.EmitLd(0);
  const int k = b.EmitConst(3);
  const int bv = b.EmitLd(4);
  b.EmitPred(a, PredCmp::kGt, 0);
  const int prod = b.EmitBin(Opcode::kMul, a, k);
  const int sum = b.EmitBin(Opcode::kAdd, prod, bv);
  b.EmitSt(8, sum);
  b.EmitResetPred();
  return {std::move(b.prog), {-2, 3, 0, 5, 10, 20, 30, 40, 99, 99, 99, 99}, 8};
}

KernelCase MakeUnrolledGemv4() {
  // Y = W0*X0 + W1*X1 + W2*X2 + W3*X3
  Builder b("unrolled_gemv4");
  const int w0 = b.EmitLd(0);
  const int x0 = b.EmitLd(16);
  const int p0 = b.EmitBin(Opcode::kMul, w0, x0);
  const int w1 = b.EmitLd(4);
  const int x1 = b.EmitLd(20);
  const int p1 = b.EmitBin(Opcode::kMul, w1, x1);
  const int a1 = b.EmitBin(Opcode::kAdd, p1, p0);
  const int w2 = b.EmitLd(8);
  const int x2 = b.EmitLd(24);
  const int p2 = b.EmitBin(Opcode::kMul, w2, x2);
  const int a2 = b.EmitBin(Opcode::kAdd, p2, a1);
  const int w3 = b.EmitLd(12);
  const int x3 = b.EmitLd(28);
  const int p3 = b.EmitBin(Opcode::kMul, w3, x3);
  const int a3 = b.EmitBin(Opcode::kAdd, p3, a2);
  b.EmitSt(32, a3);

  std::vector<int32_t> mem(36, 0);
  for (int i = 0; i < 32; ++i) {
    mem[static_cast<size_t>(i)] = (i % 7) - 2;
  }
  return {std::move(b.prog), std::move(mem), 32};
}

KernelCase MakeHighPressureMlp() {
  // Exceeds 4 simultaneously live registers across fused affine and skip connections.
  Builder b("high_pressure_mlp");
  const int x0 = b.EmitLd(0);
  const int x1 = b.EmitLd(4);
  const int x2 = b.EmitLd(8);
  const int x3 = b.EmitLd(12);
  const int x4 = b.EmitLd(16);
  const int x5 = b.EmitLd(20);
  const int m0 = b.EmitBin(Opcode::kMul, x0, x1);
  const int h0 = b.EmitBin(Opcode::kAdd, m0, x2);
  const int m1 = b.EmitBin(Opcode::kMul, x3, x4);
  const int h1 = b.EmitBin(Opcode::kAdd, m1, x5);
  const int s0 = b.EmitBin(Opcode::kAdd, h0, h1);
  const int s1 = b.EmitBin(Opcode::kAdd, s0, x0);
  const int s2 = b.EmitBin(Opcode::kAdd, s1, x3);
  const int out = b.EmitBin(Opcode::kAdd, s2, x2);
  b.EmitSt(24, out);

  std::vector<int32_t> mem = {
      2, -3, 4, 5, 6, 7, -1, 2, 10, 20, 30, 40,
      3, 5, -2, 8, 4, -2, 9, 1, 11, 22, 33, 44,
      0, 0, 0, 0,
  };
  return {std::move(b.prog), std::move(mem), 24};
}

void MustVerify(const Program& prog, const char* stage) {
  const auto res = simt::Verify(prog);
  if (!res.ok) {
    std::cerr << "VERIFIER FAILED (" << stage << "): " << res.error << "\n";
    std::exit(1);
  }
}

void RunBenchmark(const KernelCase& k, bool print_asm) {
  MustVerify(k.ssa, "SSA");
  const auto base_ra = simt::AllocateRegisters(k.ssa);
  MustVerify(base_ra.prog, "Baseline-RA");

  const auto isel = simt::SelectInstructions(k.ssa);
  MustVerify(isel.prog, "ISel");
  const auto isel_ra = simt::AllocateRegisters(isel.prog);
  MustVerify(isel_ra.prog, "ISel-RA");

  const auto cp_sched = simt::Schedule(isel.prog, SchedMode::kCriticalPath);
  MustVerify(cp_sched, "Sched-CP");
  const auto cp_ra = simt::AllocateRegisters(cp_sched);
  MustVerify(cp_ra.prog, "RA-CP");

  const auto pa_sched = simt::Schedule(isel.prog, SchedMode::kPressureAware);
  MustVerify(pa_sched, "Sched-PA");
  const auto pa_ra = simt::AllocateRegisters(pa_sched);
  MustVerify(pa_ra.prog, "RA-PA");

  const SimResult r_ssa = simt::Simulate(k.ssa, k.init_mem);
  const SimResult r_base = simt::Simulate(base_ra.prog, k.init_mem);
  const SimResult r_isel = simt::Simulate(isel_ra.prog, k.init_mem);
  const SimResult r_cp = simt::Simulate(cp_ra.prog, k.init_mem);
  const SimResult r_pa = simt::Simulate(pa_ra.prog, k.init_mem);

  if (r_ssa.global_mem != r_base.global_mem || r_ssa.global_mem != r_isel.global_mem ||
      r_ssa.global_mem != r_cp.global_mem || r_ssa.global_mem != r_pa.global_mem) {
    std::cerr << "DIFF CHECK FAILED on " << k.ssa.name << "\n";
    std::exit(1);
  }

  const auto print_row = [](const char* label, size_t insts, int fmas, int st, int ld,
                            const SimResult& r) {
    std::cout << std::left << std::setw(30) << label << " | "
              << std::right << std::setw(5) << insts << " | "
              << std::setw(4) << fmas << " | "
              << std::setw(3) << st << "/" << std::setw(2) << ld << " | "
              << std::setw(3) << r.ld_stalls << "/" << std::setw(2) << r.fma_stalls
              << "/" << std::setw(2) << r.spill_stalls << " | "
              << std::setw(6) << r.total_cycles << " | PASS\n";
  };

  std::cout << "\n=== Kernel: " << k.ssa.name << " (4-lane SIMT, R0-R3) ===\n"
            << "Pipeline                       | Insts | FMAs | Sp S/L | LD/FM/SP  | Cycles | Diff\n"
            << "-------------------------------+-------+------+--------+-----------+--------+-----\n";
  print_row("0. Unoptimized SSA (Inf Regs)", k.ssa.insts.size(), 0, 0, 0, r_ssa);
  print_row("1. No Opt + LinScan (R0-R3)", base_ra.prog.insts.size(), 0, base_ra.spill_stores,
            base_ra.spill_loads, r_base);
  print_row("2. ISel Only + LinScan", isel_ra.prog.insts.size(), isel.fma_fusions,
            isel_ra.spill_stores, isel_ra.spill_loads, r_isel);
  print_row("3. ISel + CritPath + LinScan", cp_ra.prog.insts.size(), isel.fma_fusions,
            cp_ra.spill_stores, cp_ra.spill_loads, r_cp);
  print_row("4. ISel + PressAware + LinScan", pa_ra.prog.insts.size(), isel.fma_fusions,
            pa_ra.spill_stores, pa_ra.spill_loads, r_pa);

  const int best_cycles = std::min(r_cp.total_cycles, r_pa.total_cycles);
  const double pct_vs_base = 100.0 * (r_base.total_cycles - best_cycles) / r_base.total_cycles;
  const double pct_vs_ssa = 100.0 * (r_ssa.total_cycles - best_cycles) / r_ssa.total_cycles;
  std::cout << "Cycle reduction vs No-Opt R0-R3: " << std::fixed << std::setprecision(1)
            << pct_vs_base << "% (" << r_base.total_cycles << " -> " << best_cycles << " cycles)"
            << " | vs SSA Oracle: " << pct_vs_ssa << "% (" << r_ssa.total_cycles << " -> "
            << best_cycles << ")\n";
  std::cout << "Out[" << k.out_addr << "]: [";
  for (int l = 0; l < simt::kWarpSize; ++l) {
    std::cout << r_pa.global_mem[static_cast<size_t>(k.out_addr + l)]
              << (l + 1 < simt::kWarpSize ? ", " : "]\n");
  }

  if (print_asm) {
    const auto left = simt::FormatLines(base_ra.prog);
    const auto right = simt::FormatLines(pa_ra.prog);
    const size_t rows = std::max(left.size(), right.size());
    std::cout << "\n--- Side-by-Side: No-Opt + LinScan (R0-R3) vs PressAware + LinScan (R0-R3) ---\n";
    for (size_t i = 0; i < rows; ++i) {
      const std::string l = i < left.size() ? left[i] : "";
      const std::string r = i < right.size() ? right[i] : "";
      std::cout << std::left << std::setw(36) << l << " | " << r << "\n";
    }
  }
}

void RunFuzzer(int cases, uint64_t seed) {
  const auto t0 = std::chrono::steady_clock::now();
  int64_t total_fmas = 0;
  int64_t total_spills = 0;
  int64_t sum_base_cycles = 0;
  int64_t sum_cp_cycles = 0;
  int64_t sum_pa_cycles = 0;

  for (int c = 0; c < cases; ++c) {
    std::mt19937_64 rng(seed + static_cast<uint64_t>(c));
    const auto rint = [&](int lo, int hi) {
      return std::uniform_int_distribution<int>(lo, hi)(rng);
    };

    std::vector<int32_t> mem(32);
    for (int32_t& x : mem) {
      x = rint(-50, 50);
    }

    Builder b("fuzz_" + std::to_string(c));
    std::vector<int> vregs;
    const int init_lds = rint(2, 6);
    for (int i = 0; i < init_lds; ++i) {
      vregs.push_back(b.EmitLd(rint(0, 3) * 4));
    }
    const int init_consts = rint(1, 3);
    for (int i = 0; i < init_consts; ++i) {
      vregs.push_back(b.EmitConst(rint(-10, 10)));
    }

    const int steps = rint(10, 35);
    bool in_pred = false;
    size_t outer_vregs = vregs.size();

    const auto pick = [&]() {
      return vregs[static_cast<size_t>(rint(0, static_cast<int>(vregs.size()) - 1))];
    };

    for (int s = 0; s < steps; ++s) {
      const int roll = rint(0, 99);
      if (!in_pred && roll < 12) {
        outer_vregs = vregs.size();
        b.EmitPred(pick(), PredCmp::kGt, rint(-20, 20));
        in_pred = true;
      } else if (in_pred && roll < 35) {
        b.EmitSt(rint(4, 7) * 4, pick());
        b.EmitResetPred();
        vregs.resize(outer_vregs);
        in_pred = false;
      } else if (roll < 48) {
        vregs.push_back(b.EmitBin(Opcode::kMul, pick(), pick()));
      } else if (roll < 78) {
        vregs.push_back(b.EmitBin(Opcode::kAdd, pick(), pick()));
      } else if (roll < 90) {
        vregs.push_back(b.EmitLd(rint(0, 5) * 4));
      } else {
        b.EmitSt(rint(4, 7) * 4, pick());
      }
    }
    if (in_pred) {
      b.EmitSt(rint(4, 7) * 4, pick());
      b.EmitResetPred();
      vregs.resize(outer_vregs);
    }

    for (int s = 0; s < 4 && !vregs.empty(); ++s) {
      const int v = vregs[vregs.size() - 1 - (static_cast<size_t>(s) % vregs.size())];
      b.EmitSt((4 + s) * 4, v);
    }

    const auto fail = [&](const char* why) {
      std::cerr << "FUZZ FAILURE on --seed " << seed << " case " << c << ": " << why << "\n";
      std::exit(1);
    };

    if (!simt::Verify(b.prog).ok) fail("SSA verify");
    const auto base_ra = simt::AllocateRegisters(b.prog);
    if (!simt::Verify(base_ra.prog).ok) fail("Baseline+RA verify");

    const auto isel = simt::SelectInstructions(b.prog);
    if (!simt::Verify(isel.prog).ok) fail("ISel verify");

    const auto cp_ra = simt::AllocateRegisters(simt::Schedule(isel.prog, SchedMode::kCriticalPath));
    if (!simt::Verify(cp_ra.prog).ok) fail("CP+RA verify");

    const auto pa_ra = simt::AllocateRegisters(simt::Schedule(isel.prog, SchedMode::kPressureAware));
    if (!simt::Verify(pa_ra.prog).ok) fail("PA+RA verify");

    const SimResult r_ssa = simt::Simulate(b.prog, mem);
    const SimResult r_base = simt::Simulate(base_ra.prog, mem);
    const SimResult r_isel = simt::Simulate(isel.prog, mem);
    const SimResult r_cp = simt::Simulate(cp_ra.prog, mem);
    const SimResult r_pa = simt::Simulate(pa_ra.prog, mem);

    if (r_ssa.global_mem != r_base.global_mem) fail("Baseline+RA semantic mismatch");
    if (r_ssa.global_mem != r_isel.global_mem) fail("ISel semantic mismatch");
    if (r_ssa.global_mem != r_cp.global_mem) fail("CritPath+RA semantic mismatch");
    if (r_ssa.global_mem != r_pa.global_mem) fail("PressAware+RA semantic mismatch");

    total_fmas += isel.fma_fusions;
    total_spills += base_ra.spill_stores + cp_ra.spill_stores + pa_ra.spill_stores;
    sum_base_cycles += r_base.total_cycles;
    sum_cp_cycles += r_cp.total_cycles;
    sum_pa_cycles += r_pa.total_cycles;
  }

  const auto t1 = std::chrono::steady_clock::now();
  const double elapsed_ms =
      std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count() / 1000.0;
  const double cp_delta = 100.0 * (sum_cp_cycles - sum_base_cycles) / sum_base_cycles;
  const double pa_delta = 100.0 * (sum_pa_cycles - sum_base_cycles) / sum_base_cycles;

  std::cout << "FUZZ PASS: " << cases << "/" << cases
            << " random SSA kernels bit-identical across all 4 lanes (seed=" << seed
            << ", FMAs fused=" << total_fmas << ", spills=" << total_spills << ")\n"
            << "Aggregate cycles (R0-R3): No-Opt=" << sum_base_cycles
            << ", CritPath=" << sum_cp_cycles << " (" << std::showpos << std::fixed
            << std::setprecision(1) << cp_delta << "%)" << std::noshowpos
            << ", PressAware=" << sum_pa_cycles << " (" << std::showpos << pa_delta << "%)"
            << std::noshowpos << "\n"
            << "Elapsed: " << std::setprecision(1) << elapsed_ms << " ms\n";
}

}  // namespace

int main(int argc, char** argv) {
  if (argc >= 2 && std::string(argv[1]) == "--fuzz") {
    const int cases = (argc >= 3) ? std::atoi(argv[2]) : 10000;
    const uint64_t seed = (argc >= 5 && std::string(argv[3]) == "--seed")
                              ? static_cast<uint64_t>(std::strtoull(argv[4], nullptr, 10))
                              : 42;
    RunFuzzer(cases, seed);
    return 0;
  }

  RunBenchmark(MakePredicatedAxpy(), true);
  RunBenchmark(MakeUnrolledGemv4(), false);
  RunBenchmark(MakeHighPressureMlp(), true);
  return 0;
}
