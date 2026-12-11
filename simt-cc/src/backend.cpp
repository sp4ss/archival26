#include "simt/passes.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace simt {
namespace {

struct DagEdge {
  int to;
  int weight;
};

struct LiveInterval {
  int vreg;
  int start;
  int end;
  bool unspillable;
};

}  // namespace

ISelResult SelectInstructions(const Program& ssa_prog) {
  const size_t n = ssa_prog.insts.size();
  std::vector<int> def_idx(static_cast<size_t>(ssa_prog.num_vregs), -1);
  std::vector<int> use_count(static_cast<size_t>(ssa_prog.num_vregs), 0);
  std::vector<int> mask_epoch(n, 0);

  int epoch = 0;
  for (size_t i = 0; i < n; ++i) {
    const Inst& inst = ssa_prog.insts[i];
    if (TouchesExecMask(inst.op)) {
      ++epoch;
    }
    mask_epoch[i] = epoch;
    if (WritesDst(inst.op)) {
      def_idx[static_cast<size_t>(inst.dst)] = static_cast<int>(i);
    }
    for (int k = 0; k < inst.num_srcs; ++k) {
      ++use_count[static_cast<size_t>(inst.srcs[k])];
    }
  }

  std::vector<Inst> lowered = ssa_prog.insts;
  std::vector<bool> dead(n, false);
  int fusions = 0;

  for (size_t i = 0; i < n; ++i) {
    if (lowered[i].op != Opcode::kAdd) {
      continue;
    }
    for (int side = 0; side < 2; ++side) {
      const int cand = lowered[i].srcs[side];
      const int other = lowered[i].srcs[1 - side];
      const int def = def_idx[static_cast<size_t>(cand)];
      if (def >= 0 && !dead[static_cast<size_t>(def)] &&
          lowered[static_cast<size_t>(def)].op == Opcode::kMul &&
          use_count[static_cast<size_t>(cand)] == 1 &&
          mask_epoch[static_cast<size_t>(def)] == mask_epoch[i]) {
        const Inst& mul = lowered[static_cast<size_t>(def)];
        lowered[i].op = Opcode::kFma;
        lowered[i].srcs = {mul.srcs[0], mul.srcs[1], other};
        lowered[i].num_srcs = 3;
        dead[static_cast<size_t>(def)] = true;
        ++fusions;
        break;
      }
    }
  }

  // Compact live instructions and renumber virtual registers densely.
  Program out;
  out.name = ssa_prog.name;
  std::vector<int> vmap(static_cast<size_t>(ssa_prog.num_vregs), kNoReg);
  for (size_t i = 0; i < n; ++i) {
    if (dead[i]) {
      continue;
    }
    Inst inst = lowered[i];
    for (int k = 0; k < inst.num_srcs; ++k) {
      inst.srcs[k] = vmap[static_cast<size_t>(inst.srcs[k])];
    }
    if (WritesDst(inst.op)) {
      const int new_vreg = out.num_vregs++;
      vmap[static_cast<size_t>(inst.dst)] = new_vreg;
      inst.dst = new_vreg;
    }
    out.insts.push_back(inst);
  }
  return {std::move(out), fusions};
}

Program Schedule(const Program& prog, SchedMode mode) {
  const int n = static_cast<int>(prog.insts.size());
  if (n == 0) {
    return prog;
  }

  std::vector<std::vector<DagEdge>> adj(static_cast<size_t>(n));
  std::vector<int> in_deg(static_cast<size_t>(n), 0);
  const auto add_edge = [&](int u, int v, int weight) {
    if (u < 0 || u == v) {
      return;
    }
    adj[static_cast<size_t>(u)].push_back({v, weight});
    ++in_deg[static_cast<size_t>(v)];
  };

  std::vector<int> last_def(static_cast<size_t>(prog.num_vregs), -1);
  std::vector<std::vector<int>> reg_readers(static_cast<size_t>(prog.num_vregs));
  std::vector<int> rem_uses(static_cast<size_t>(prog.num_vregs), 0);

  int last_mask_write = -1;
  std::vector<int> mask_readers;
  std::unordered_map<int32_t, int> last_store;
  std::unordered_map<int32_t, std::vector<int>> loads_since_store;

  for (int i = 0; i < n; ++i) {
    const Inst& inst = prog.insts[static_cast<size_t>(i)];

    for (int k = 0; k < inst.num_srcs; ++k) {
      const size_t s = static_cast<size_t>(inst.srcs[k]);
      ++rem_uses[s];
      if (last_def[s] != -1) {
        add_edge(last_def[s], i, Latency(prog.insts[static_cast<size_t>(last_def[s])].op));
      }
      reg_readers[s].push_back(i);
    }
    if (WritesDst(inst.op)) {
      const size_t d = static_cast<size_t>(inst.dst);
      for (int reader : reg_readers[d]) {
        add_edge(reader, i, 0);
      }
      if (last_def[d] != -1) {
        add_edge(last_def[d], i, 1);
      }
      last_def[d] = i;
      reg_readers[d].clear();
    }

    if (TouchesExecMask(inst.op)) {
      for (int reader : mask_readers) {
        add_edge(reader, i, 1);
      }
      if (last_mask_write != -1) {
        add_edge(last_mask_write, i, 1);
      }
      last_mask_write = i;
      mask_readers.clear();
    } else if (IsPredicated(inst.op)) {
      if (last_mask_write != -1) {
        add_edge(last_mask_write, i, 1);
      }
      mask_readers.push_back(i);
    }

    if (inst.op == Opcode::kLdGlobal) {
      if (auto it = last_store.find(inst.imm); it != last_store.end()) {
        add_edge(it->second, i, 1);
      }
      loads_since_store[inst.imm].push_back(i);
    } else if (inst.op == Opcode::kStGlobal) {
      if (auto it = last_store.find(inst.imm); it != last_store.end()) {
        add_edge(it->second, i, 1);
      }
      for (int load_idx : loads_since_store[inst.imm]) {
        add_edge(load_idx, i, 1);
      }
      last_store[inst.imm] = i;
      loads_since_store[inst.imm].clear();
    }
  }

  // Input order 0..n-1 is already topological, so reverse sweep computes critical paths.
  std::vector<int> cp(static_cast<size_t>(n), 0);
  for (int u = n - 1; u >= 0; --u) {
    cp[static_cast<size_t>(u)] = Latency(prog.insts[static_cast<size_t>(u)].op);
    for (const DagEdge& edge : adj[static_cast<size_t>(u)]) {
      cp[static_cast<size_t>(u)] =
          std::max(cp[static_cast<size_t>(u)], edge.weight + cp[static_cast<size_t>(edge.to)]);
    }
  }

  std::vector<int> ready;
  std::vector<int> earliest(static_cast<size_t>(n), 0);
  for (int i = 0; i < n; ++i) {
    if (in_deg[static_cast<size_t>(i)] == 0) {
      ready.push_back(i);
    }
  }

  const auto delta_reg = [&](int u) {
    const Inst& inst = prog.insts[static_cast<size_t>(u)];
    int freed = 0;
    for (int k = 0; k < inst.num_srcs; ++k) {
      const int s = inst.srcs[k];
      bool seen = false;
      for (int j = 0; j < k; ++j) {
        if (inst.srcs[j] == s) {
          seen = true;
          break;
        }
      }
      if (seen) {
        continue;
      }
      int uses_here = 0;
      for (int j = k; j < inst.num_srcs; ++j) {
        if (inst.srcs[j] == s) {
          ++uses_here;
        }
      }
      if (rem_uses[static_cast<size_t>(s)] == uses_here) {
        ++freed;
      }
    }
    const int added = (WritesDst(inst.op) && rem_uses[static_cast<size_t>(inst.dst)] > 0) ? 1 : 0;
    return added - freed;
  };

  Program out;
  out.name = prog.name;
  out.num_vregs = prog.num_vregs;
  out.insts.reserve(static_cast<size_t>(n));

  int cur_cycle = 0;
  int live_count = 0;

  while (!ready.empty()) {
    // Under pressure-aware scheduling, avoid exceeding kNumPhysRegs when a non-increasing
    // instruction is available in the ready set (even if it requires waiting for a load).
    bool throttle_pressure = false;
    if (mode == SchedMode::kPressureAware && live_count >= kNumPhysRegs) {
      for (int u : ready) {
        if (delta_reg(u) <= 0) {
          throttle_pressure = true;
          break;
        }
      }
    }

    int min_ready = std::numeric_limits<int>::max();
    for (int u : ready) {
      if (throttle_pressure && delta_reg(u) > 0) {
        continue;
      }
      min_ready = std::min(min_ready, earliest[static_cast<size_t>(u)]);
    }
    if (min_ready > cur_cycle) {
      cur_cycle = min_ready;
    }

    size_t best_pos = 0;
    bool found = false;
    for (size_t idx = 0; idx < ready.size(); ++idx) {
      const int u = ready[idx];
      if (throttle_pressure && delta_reg(u) > 0) {
        continue;
      }
      if (earliest[static_cast<size_t>(u)] > cur_cycle) {
        continue;
      }
      if (!found) {
        best_pos = idx;
        found = true;
        continue;
      }

      const int b = ready[best_pos];
      bool better = false;
      if (mode == SchedMode::kCriticalPath) {
        better = (cp[static_cast<size_t>(u)] != cp[static_cast<size_t>(b)])
                     ? (cp[static_cast<size_t>(u)] > cp[static_cast<size_t>(b)])
                     : (u < b);
      } else {
        const int du = delta_reg(u);
        const int db = delta_reg(b);
        if (live_count >= kNumPhysRegs - 1) {
          if (du != db) {
            better = du < db;
          } else if (cp[static_cast<size_t>(u)] != cp[static_cast<size_t>(b)]) {
            better = cp[static_cast<size_t>(u)] > cp[static_cast<size_t>(b)];
          } else {
            better = u < b;
          }
        } else {
          if (cp[static_cast<size_t>(u)] != cp[static_cast<size_t>(b)]) {
            better = cp[static_cast<size_t>(u)] > cp[static_cast<size_t>(b)];
          } else if (du != db) {
            better = du < db;
          } else {
            better = u < b;
          }
        }
      }
      if (better) {
        best_pos = idx;
      }
    }

    const int u = ready[best_pos];
    ready.erase(ready.begin() + static_cast<std::ptrdiff_t>(best_pos));
    const Inst& inst = prog.insts[static_cast<size_t>(u)];
    out.insts.push_back(inst);

    for (int k = 0; k < inst.num_srcs; ++k) {
      if (--rem_uses[static_cast<size_t>(inst.srcs[k])] == 0) {
        --live_count;
      }
    }
    if (WritesDst(inst.op) && rem_uses[static_cast<size_t>(inst.dst)] > 0) {
      ++live_count;
    }

    for (const DagEdge& edge : adj[static_cast<size_t>(u)]) {
      earliest[static_cast<size_t>(edge.to)] =
          std::max(earliest[static_cast<size_t>(edge.to)], cur_cycle + edge.weight);
      if (--in_deg[static_cast<size_t>(edge.to)] == 0) {
        ready.push_back(edge.to);
      }
    }
    ++cur_cycle;
  }

  assert(static_cast<int>(out.insts.size()) == n);
  return out;
}

RegAllocResult AllocateRegisters(Program prog) {
  while (true) {
    std::vector<int> start(static_cast<size_t>(prog.num_vregs), -1);
    std::vector<int> end(static_cast<size_t>(prog.num_vregs), -1);
    std::vector<bool> unspill(static_cast<size_t>(prog.num_vregs), false);

    for (int i = 0; i < static_cast<int>(prog.insts.size()); ++i) {
      const Inst& inst = prog.insts[static_cast<size_t>(i)];
      if (WritesDst(inst.op)) {
        start[static_cast<size_t>(inst.dst)] = i;
        end[static_cast<size_t>(inst.dst)] = i;
        unspill[static_cast<size_t>(inst.dst)] = inst.unspillable;
      }
      for (int k = 0; k < inst.num_srcs; ++k) {
        end[static_cast<size_t>(inst.srcs[k])] = std::max(end[static_cast<size_t>(inst.srcs[k])], i);
      }
    }

    std::vector<LiveInterval> intervals;
    intervals.reserve(static_cast<size_t>(prog.num_vregs));
    for (int v = 0; v < prog.num_vregs; ++v) {
      if (start[static_cast<size_t>(v)] >= 0) {
        intervals.push_back(
            {v, start[static_cast<size_t>(v)], end[static_cast<size_t>(v)], unspill[static_cast<size_t>(v)]});
      }
    }
    std::sort(intervals.begin(), intervals.end(), [](const LiveInterval& a, const LiveInterval& b) {
      if (a.start != b.start) return a.start < b.start;
      if (a.end != b.end) return a.end < b.end;
      return a.vreg < b.vreg;
    });

    std::vector<int> reg_map(static_cast<size_t>(prog.num_vregs), kNoReg);
    std::array<bool, kNumPhysRegs> reg_free = {true, true, true, true};
    std::vector<LiveInterval> active;
    int spill_vreg = kNoReg;

    for (const LiveInterval& cur : intervals) {
      // Sources are read before dst is written, so intervals ending at cur.start expire immediately.
      for (auto it = active.begin(); it != active.end();) {
        if (it->end <= cur.start) {
          reg_free[static_cast<size_t>(reg_map[static_cast<size_t>(it->vreg)])] = true;
          it = active.erase(it);
        } else {
          ++it;
        }
      }

      int chosen = kNoReg;
      for (int r = 0; r < kNumPhysRegs; ++r) {
        if (reg_free[static_cast<size_t>(r)]) {
          chosen = r;
          break;
        }
      }

      if (chosen != kNoReg) {
        reg_free[static_cast<size_t>(chosen)] = false;
        reg_map[static_cast<size_t>(cur.vreg)] = chosen;
        active.push_back(cur);
      } else {
        int best_end = -1;
        for (const LiveInterval& a : active) {
          if (!a.unspillable && a.end > best_end) {
            best_end = a.end;
            spill_vreg = a.vreg;
          }
        }
        if (!cur.unspillable && cur.end > best_end) {
          spill_vreg = cur.vreg;
        }
        assert(spill_vreg != kNoReg);
        break;
      }
    }

    if (spill_vreg == kNoReg) {
      int stores = 0;
      int loads = 0;
      for (Inst& inst : prog.insts) {
        if (WritesDst(inst.op)) {
          inst.dst = reg_map[static_cast<size_t>(inst.dst)];
        }
        for (int k = 0; k < inst.num_srcs; ++k) {
          inst.srcs[k] = reg_map[static_cast<size_t>(inst.srcs[k])];
        }
        if (inst.op == Opcode::kSpillStore) ++stores;
        if (inst.op == Opcode::kSpillLoad) ++loads;
      }
      prog.is_allocated = true;
      return {std::move(prog), stores, loads};
    }

    // Rewrite spilled vreg into SPILL_STORE after def and SPILL_LOAD before each use, then re-scan.
    const int slot = prog.num_spill_slots++;
    std::vector<Inst> rewritten;
    rewritten.reserve(prog.insts.size() + 4);
    for (Inst inst : prog.insts) {
      bool uses_spilled = false;
      for (int k = 0; k < inst.num_srcs; ++k) {
        if (inst.srcs[k] == spill_vreg) {
          uses_spilled = true;
        }
      }
      if (uses_spilled) {
        const int tmp = prog.num_vregs++;
        Inst ld{};
        ld.op = Opcode::kSpillLoad;
        ld.dst = tmp;
        ld.imm = slot;
        ld.unspillable = true;
        rewritten.push_back(ld);
        for (int k = 0; k < inst.num_srcs; ++k) {
          if (inst.srcs[k] == spill_vreg) {
            inst.srcs[k] = tmp;
          }
        }
      }
      const bool defines_spilled = WritesDst(inst.op) && inst.dst == spill_vreg;
      if (defines_spilled) {
        inst.unspillable = true;
      }
      rewritten.push_back(inst);
      if (defines_spilled) {
        Inst st{};
        st.op = Opcode::kSpillStore;
        st.srcs[0] = spill_vreg;
        st.num_srcs = 1;
        st.imm = slot;
        rewritten.push_back(st);
      }
    }
    prog.insts = std::move(rewritten);
  }
}

}  // namespace simt
