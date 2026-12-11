#include "rules.hpp"

#include <chrono>
#include <cstdint>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <string>
#include <tuple>
#include <vector>

namespace {

std::uint32_t next_random(std::uint32_t& state) {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}

rules::Event make_event(std::uint32_t& state) {
  const double amount = static_cast<double>(next_random(state) % 1000);
  const double risk = static_cast<double>(next_random(state) % 12);
  const char* country = (next_random(state) & 1) == 0 ? "US" : "GB";
  const char* category = (next_random(state) & 1) == 0 ? "book" : "adult";
  return {{"amount", amount}, {"risk.score", risk}, {"country", std::string(country)},
          {"merchant.category", std::string(category)}};
}

}  // namespace

int main(int argc, char** argv) {
  const std::size_t events = argc > 1 ? std::stoull(argv[1]) : 100000;
  const std::size_t runs = argc > 2 ? std::stoull(argv[2]) : 30;
  const std::uint32_t seed = argc > 3 ? static_cast<std::uint32_t>(std::stoul(argv[3])) : 2135587861u;
  const std::string output = argc > 4 ? argv[4] : "rules-jit/results/t1_mac_rules_bench.json";
  const rules::Schema schema{{{"amount", rules::ValueType::Number},
                              {"country", rules::ValueType::String},
                              {"risk.score", rules::ValueType::Number},
                              {"merchant.category", rules::ValueType::String}}};
  const auto compiled = rules::compile(
      "block amount > 800 and country in [\"US\", \"CA\"];\n"
      "review risk.score >= 9;\n"
      "allow merchant.category = \"book\";\n", schema);
  if (!compiled.ok()) return 1;
  const auto bytecode = rules::compile_bytecode(compiled.program);
  std::uint32_t state = seed;
  std::vector<rules::Event> corpus;
  corpus.reserve(events);
  for (std::size_t i = 0; i < events; ++i) corpus.push_back(make_event(state));
  for (int i = 0; i < 2; ++i) for (const auto& event : corpus) (void)rules::evaluate_tree(compiled.program, event);

  auto measure = [&](bool vm) {
    std::vector<double> samples;
    samples.reserve(runs);
    std::size_t checksum = 0;
    for (std::size_t run = 0; run < runs; ++run) {
      const auto begin = std::chrono::steady_clock::now();
      for (const auto& event : corpus)
        checksum += static_cast<std::size_t>(vm ? rules::evaluate_bytecode(bytecode, event)
                                                : rules::evaluate_tree(compiled.program, event));
      const auto end = std::chrono::steady_clock::now();
      samples.push_back(std::chrono::duration<double, std::nano>(end - begin).count());
    }
    std::sort(samples.begin(), samples.end());
    return std::tuple<double, double, std::size_t>{samples[samples.size() / 2],
                                                    samples[samples.size() * 5 / 100], checksum};
  };
  const auto tree = measure(false);
  const auto vm = measure(true);
  std::size_t mismatches = 0;
  for (const auto& event : corpus)
    mismatches += rules::evaluate_tree(compiled.program, event) != rules::evaluate_bytecode(bytecode, event);

  std::ofstream file(output);
  if (!file) return 2;
  file << "{\n"
       << "  \"label\": \"T1-mac\",\n"
       << "  \"seed\": " << seed << ",\n"
       << "  \"events\": " << events << ",\n"
       << "  \"runs\": " << runs << ",\n"
       << "  \"tree_median_ns\": " << std::get<0>(tree) << ",\n"
       << "  \"tree_p05_ns\": " << std::get<1>(tree) << ",\n"
       << "  \"bytecode_median_ns\": " << std::get<0>(vm) << ",\n"
       << "  \"bytecode_p05_ns\": " << std::get<1>(vm) << ",\n"
       << "  \"differential_mismatches\": " << mismatches << ",\n"
       << "  \"tree_checksum\": " << std::get<2>(tree) << ",\n"
       << "  \"bytecode_checksum\": " << std::get<2>(vm) << "\n"
       << "}\n";
  std::cout << "wrote " << output << ", mismatches=" << mismatches << '\n';
  return mismatches == 0 ? 0 : 3;
}
