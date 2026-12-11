#ifndef SIMT_PASSES_HPP_
#define SIMT_PASSES_HPP_

#include <cstdint>
#include <vector>

#include "simt/ir.hpp"

namespace simt {

enum class SchedMode { kCriticalPath, kPressureAware };

struct ISelResult {
  Program prog;
  int fma_fusions = 0;
};

struct RegAllocResult {
  Program prog;
  int spill_stores = 0;
  int spill_loads = 0;
};

VerifyResult Verify(const Program& prog);
ISelResult SelectInstructions(const Program& ssa_prog);
Program Schedule(const Program& prog, SchedMode mode);
RegAllocResult AllocateRegisters(Program prog);
SimResult Simulate(const Program& prog, const std::vector<int32_t>& init_mem);

}  // namespace simt

#endif  // SIMT_PASSES_HPP_
