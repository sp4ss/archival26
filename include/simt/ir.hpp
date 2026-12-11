#ifndef SIMT_IR_HPP_
#define SIMT_IR_HPP_

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace simt {

inline constexpr int kWarpSize = 4;
inline constexpr int kNumPhysRegs = 4;
inline constexpr int kNoReg = -1;

enum class Opcode : uint8_t {
  kConst,       // dst = imm
  kLdGlobal,    // dst[l] = mem[imm + l]           (latency: 10)
  kStGlobal,    // mem[imm + l] = src0[l]          (latency: 1)
  kAdd,         // dst = src0 + src1               (latency: 1)
  kMul,         // dst = src0 * src1               (latency: 1)
  kFma,         // dst = src0 * src1 + src2        (latency: 2)
  kSetPred,     // exec_mask &= cmp(src0[l], imm)  (latency: 1)
  kResetPred,   // exec_mask = 0b1111              (latency: 1)
  kSpillStore,  // scratch[imm] = src0 (unmasked)  (latency: 4)
  kSpillLoad,   // dst = scratch[imm]  (unmasked)  (latency: 4)
};

enum class PredCmp : uint8_t { kGt, kGe, kEq, kNe };

constexpr int Latency(Opcode op) {
  switch (op) {
    case Opcode::kLdGlobal:
      return 10;
    case Opcode::kSpillStore:
    case Opcode::kSpillLoad:
      return 4;
    case Opcode::kFma:
      return 2;
    default:
      return 1;
  }
}

constexpr int ExpectedSrcs(Opcode op) {
  switch (op) {
    case Opcode::kConst:
    case Opcode::kLdGlobal:
    case Opcode::kResetPred:
    case Opcode::kSpillLoad:
      return 0;
    case Opcode::kStGlobal:
    case Opcode::kSetPred:
    case Opcode::kSpillStore:
      return 1;
    case Opcode::kAdd:
    case Opcode::kMul:
      return 2;
    case Opcode::kFma:
      return 3;
  }
  return 0;
}

constexpr bool WritesDst(Opcode op) {
  return op != Opcode::kStGlobal && op != Opcode::kSetPred &&
         op != Opcode::kResetPred && op != Opcode::kSpillStore;
}

constexpr bool TouchesExecMask(Opcode op) {
  return op == Opcode::kSetPred || op == Opcode::kResetPred;
}

constexpr bool IsPredicated(Opcode op) {
  return op != Opcode::kSpillStore && op != Opcode::kSpillLoad &&
         op != Opcode::kResetPred;
}

inline int32_t WrapAdd(int32_t a, int32_t b) {
  return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b));
}

inline int32_t WrapMul(int32_t a, int32_t b) {
  return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b));
}

struct Inst {
  Opcode op{};
  int dst = kNoReg;
  std::array<int, 3> srcs = {kNoReg, kNoReg, kNoReg};
  int num_srcs = 0;
  int32_t imm = 0;
  PredCmp cmp = PredCmp::kGt;
  bool unspillable = false;
};

struct Program {
  std::string name;
  std::vector<Inst> insts;
  bool is_allocated = false;
  int num_vregs = 0;
  int num_spill_slots = 0;
};

struct VerifyResult {
  bool ok = true;
  std::string error;
};

struct SimResult {
  std::vector<int32_t> global_mem;
  int total_cycles = 0;
  int total_stalls = 0;
  int ld_stalls = 0;
  int fma_stalls = 0;
  int spill_stalls = 0;
};

std::string_view OpcodeName(Opcode op);
std::string_view PredCmpSymbol(PredCmp cmp);
std::string FormatInst(const Inst& inst, bool allocated);
std::vector<std::string> FormatLines(const Program& prog);

}  // namespace simt

#endif  // SIMT_IR_HPP_
