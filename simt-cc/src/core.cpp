#include "simt/passes.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace simt {
namespace {

bool EvalPredCmp(PredCmp cmp, int32_t lhs, int32_t rhs) {
  switch (cmp) {
    case PredCmp::kGt:
      return lhs > rhs;
    case PredCmp::kGe:
      return lhs >= rhs;
    case PredCmp::kEq:
      return lhs == rhs;
    case PredCmp::kNe:
      return lhs != rhs;
  }
  return false;
}

}  // namespace

std::string_view OpcodeName(Opcode op) {
  switch (op) {
    case Opcode::kConst:
      return "CONST";
    case Opcode::kLdGlobal:
      return "LD_GLOBAL";
    case Opcode::kStGlobal:
      return "ST_GLOBAL";
    case Opcode::kAdd:
      return "ADD";
    case Opcode::kMul:
      return "MUL";
    case Opcode::kFma:
      return "FMA";
    case Opcode::kSetPred:
      return "SET_PRED";
    case Opcode::kResetPred:
      return "RESET_PRED";
    case Opcode::kSpillStore:
      return "SPILL_STORE";
    case Opcode::kSpillLoad:
      return "SPILL_LOAD";
  }
  return "UNKNOWN";
}

std::string_view PredCmpSymbol(PredCmp cmp) {
  switch (cmp) {
    case PredCmp::kGt:
      return ">";
    case PredCmp::kGe:
      return ">=";
    case PredCmp::kEq:
      return "==";
    case PredCmp::kNe:
      return "!=";
  }
  return "?";
}

std::string FormatInst(const Inst& inst, bool allocated) {
  const char prefix = allocated ? 'R' : 'v';
  std::ostringstream os;
  os << OpcodeName(inst.op);
  if (WritesDst(inst.op)) {
    os << ' ' << prefix << inst.dst;
  }
  for (int k = 0; k < inst.num_srcs; ++k) {
    os << ((WritesDst(inst.op) || k > 0) ? ", " : " ") << prefix << inst.srcs[k];
  }
  switch (inst.op) {
    case Opcode::kConst:
      os << ", #" << inst.imm;
      break;
    case Opcode::kLdGlobal:
    case Opcode::kStGlobal:
      os << ", [" << inst.imm << "]";
      break;
    case Opcode::kSpillStore:
    case Opcode::kSpillLoad:
      os << ", [sp+" << inst.imm << "]";
      break;
    case Opcode::kSetPred:
      os << ' ' << PredCmpSymbol(inst.cmp) << " #" << inst.imm;
      break;
    default:
      break;
  }
  return os.str();
}

std::vector<std::string> FormatLines(const Program& prog) {
  std::vector<std::string> lines;
  lines.reserve(prog.insts.size());
  for (size_t i = 0; i < prog.insts.size(); ++i) {
    std::ostringstream os;
    if (i < 10) {
      os << ' ';
    }
    os << i << ": " << FormatInst(prog.insts[i], prog.is_allocated);
    lines.push_back(os.str());
  }
  return lines;
}

VerifyResult Verify(const Program& prog) {
  const int max_reg = prog.is_allocated ? kNumPhysRegs : prog.num_vregs;
  std::vector<bool> defined(static_cast<size_t>(std::max(0, max_reg)), false);
  std::vector<bool> slot_init(static_cast<size_t>(std::max(0, prog.num_spill_slots)), false);

  for (size_t i = 0; i < prog.insts.size(); ++i) {
    const Inst& inst = prog.insts[i];
    if (inst.num_srcs != ExpectedSrcs(inst.op)) {
      return {false, "Inst " + std::to_string(i) + ": wrong source arity"};
    }
    if ((inst.op == Opcode::kLdGlobal || inst.op == Opcode::kStGlobal) &&
        (inst.imm < 0 || inst.imm % kWarpSize != 0)) {
      return {false, "Inst " + std::to_string(i) + ": unaligned or negative global address"};
    }
    for (int k = 0; k < inst.num_srcs; ++k) {
      const int reg = inst.srcs[k];
      if (reg < 0 || reg >= max_reg) {
        return {false, "Inst " + std::to_string(i) + ": src reg out of range"};
      }
      if (!defined[static_cast<size_t>(reg)]) {
        return {false, "Inst " + std::to_string(i) + ": use before def on reg " + std::to_string(reg)};
      }
    }
    if (inst.op == Opcode::kSpillLoad) {
      if (inst.imm < 0 || inst.imm >= prog.num_spill_slots ||
          !slot_init[static_cast<size_t>(inst.imm)]) {
        return {false, "Inst " + std::to_string(i) + ": SPILL_LOAD from uninitialized slot"};
      }
    }
    if (inst.op == Opcode::kSpillStore) {
      if (inst.imm < 0 || inst.imm >= prog.num_spill_slots) {
        return {false, "Inst " + std::to_string(i) + ": SPILL_STORE slot out of range"};
      }
      slot_init[static_cast<size_t>(inst.imm)] = true;
    }
    if (WritesDst(inst.op)) {
      if (inst.dst < 0 || inst.dst >= max_reg) {
        return {false, "Inst " + std::to_string(i) + ": dst reg out of range"};
      }
      if (!prog.is_allocated && defined[static_cast<size_t>(inst.dst)]) {
        return {false, "Inst " + std::to_string(i) + ": SSA violation (multiple defs)"};
      }
      defined[static_cast<size_t>(inst.dst)] = true;
    }
  }
  return {true, ""};
}

SimResult Simulate(const Program& prog, const std::vector<int32_t>& init_mem) {
  const size_t num_regs = static_cast<size_t>(prog.is_allocated ? kNumPhysRegs : prog.num_vregs);
  std::vector<std::array<int32_t, kWarpSize>> regs(num_regs, {0, 0, 0, 0});
  std::vector<int> ready_cycle(num_regs, 0);
  std::vector<Opcode> producer(num_regs, Opcode::kAdd);
  std::vector<std::array<int32_t, kWarpSize>> scratch(
      static_cast<size_t>(std::max(0, prog.num_spill_slots)), {0, 0, 0, 0});

  SimResult res;
  res.global_mem = init_mem;
  uint8_t exec_mask = 0b1111;
  int cycle = 0;

  for (const Inst& inst : prog.insts) {
    int stall_until = cycle;
    Opcode blocker = Opcode::kAdd;
    for (int k = 0; k < inst.num_srcs; ++k) {
      const size_t reg = static_cast<size_t>(inst.srcs[k]);
      if (ready_cycle[reg] > stall_until) {
        stall_until = ready_cycle[reg];
        blocker = producer[reg];
      }
    }
    if (stall_until > cycle) {
      const int delta = stall_until - cycle;
      res.total_stalls += delta;
      if (blocker == Opcode::kLdGlobal) {
        res.ld_stalls += delta;
      } else if (blocker == Opcode::kFma) {
        res.fma_stalls += delta;
      } else if (blocker == Opcode::kSpillLoad) {
        res.spill_stalls += delta;
      }
      cycle = stall_until;
    }

    // Snapshot source operands before writing dst to support in-place updates (e.g. R0 = R0 + R1).
    std::array<std::array<int32_t, kWarpSize>, 3> src_vals{};
    for (int k = 0; k < inst.num_srcs; ++k) {
      src_vals[k] = regs[static_cast<size_t>(inst.srcs[k])];
    }

    const auto lane_active = [exec_mask](int lane) {
      return ((exec_mask >> lane) & 1u) != 0;
    };

    switch (inst.op) {
      case Opcode::kConst:
        for (int l = 0; l < kWarpSize; ++l) {
          if (lane_active(l)) regs[static_cast<size_t>(inst.dst)][l] = inst.imm;
        }
        break;
      case Opcode::kLdGlobal:
        assert(inst.imm >= 0 && static_cast<size_t>(inst.imm + kWarpSize) <= res.global_mem.size());
        for (int l = 0; l < kWarpSize; ++l) {
          if (lane_active(l)) {
            regs[static_cast<size_t>(inst.dst)][l] = res.global_mem[static_cast<size_t>(inst.imm + l)];
          }
        }
        break;
      case Opcode::kStGlobal:
        assert(inst.imm >= 0 && static_cast<size_t>(inst.imm + kWarpSize) <= res.global_mem.size());
        for (int l = 0; l < kWarpSize; ++l) {
          if (lane_active(l)) {
            res.global_mem[static_cast<size_t>(inst.imm + l)] = src_vals[0][l];
          }
        }
        break;
      case Opcode::kAdd:
        for (int l = 0; l < kWarpSize; ++l) {
          if (lane_active(l)) {
            regs[static_cast<size_t>(inst.dst)][l] = WrapAdd(src_vals[0][l], src_vals[1][l]);
          }
        }
        break;
      case Opcode::kMul:
        for (int l = 0; l < kWarpSize; ++l) {
          if (lane_active(l)) {
            regs[static_cast<size_t>(inst.dst)][l] = WrapMul(src_vals[0][l], src_vals[1][l]);
          }
        }
        break;
      case Opcode::kFma:
        for (int l = 0; l < kWarpSize; ++l) {
          if (lane_active(l)) {
            regs[static_cast<size_t>(inst.dst)][l] =
                WrapAdd(WrapMul(src_vals[0][l], src_vals[1][l]), src_vals[2][l]);
          }
        }
        break;
      case Opcode::kSetPred:
        for (int l = 0; l < kWarpSize; ++l) {
          if (lane_active(l) && !EvalPredCmp(inst.cmp, src_vals[0][l], inst.imm)) {
            exec_mask &= static_cast<uint8_t>(~(1u << l));
          }
        }
        break;
      case Opcode::kResetPred:
        exec_mask = 0b1111;
        break;
      case Opcode::kSpillStore:
        scratch[static_cast<size_t>(inst.imm)] = src_vals[0];
        break;
      case Opcode::kSpillLoad:
        regs[static_cast<size_t>(inst.dst)] = scratch[static_cast<size_t>(inst.imm)];
        break;
    }

    if (WritesDst(inst.op)) {
      ready_cycle[static_cast<size_t>(inst.dst)] = cycle + Latency(inst.op);
      producer[static_cast<size_t>(inst.dst)] = inst.op;
    }
    ++cycle;
  }

  res.total_cycles = cycle;
  return res;
}

}  // namespace simt
