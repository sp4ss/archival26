#include "parser.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <numeric>
#include <new>
#include <string>
#include <vector>

namespace {
std::atomic<std::size_t> allocation_count{0};
std::atomic<bool> allocation_tracking{false};
}

void* operator new(std::size_t size) {
  if (void* pointer = std::malloc(size)) {
    if (allocation_tracking.load(std::memory_order_relaxed)) {
      allocation_count.fetch_add(1, std::memory_order_relaxed);
    }
    return pointer;
  }
  throw std::bad_alloc();
}

void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }

namespace {

struct Sample {
  std::string name;
  double median_ns;
  double p05_ns;
  double p95_ns;
  double mean_ns;
  std::size_t work;
  std::size_t allocations;
};

std::string repeat_source(const std::string& source, int scale) {
  std::string corpus;
  corpus.reserve(source.size() * static_cast<std::size_t>(scale));
  for (int i = 0; i < scale; ++i) corpus += source;
  return corpus;
}

std::uint32_t next_random(std::uint32_t& state) {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}

std::string generate_source(std::size_t lines, std::uint32_t seed) {
  std::uint32_t state = seed;
  std::string source;
  source.reserve(lines * 64);
  for (std::size_t line = 0; line < lines; ++line) {
    const int amount = static_cast<int>(next_random(state) % 100000);
    const int shape = static_cast<int>(next_random(state) % 4);
    if (shape == 0) {
      source += "allow amount > " + std::to_string(amount) +
                " and country in [\"US\", \"CA\"];\n";
    } else if (shape == 1) {
      source += "review not (risk.score >= " + std::to_string(amount % 10) + ");\n";
    } else if (shape == 2) {
      source += "block merchant.category in [\"adult\", \"gambling\"];\n";
    } else {
      source += "allow customer.id = \"cus_" + std::to_string(next_random(state)) + "\";\n";
    }
  }
  return source;
}

Sample measure(const std::string& name, const std::string& source, int runs,
               const std::function<std::size_t(std::string_view)>& operation) {
  for (int i = 0; i < 3; ++i) operation(source);
  std::vector<double> samples;
  samples.reserve(static_cast<std::size_t>(runs));
  std::size_t work = 0;
  std::size_t allocations = 0;
  allocation_tracking.store(false, std::memory_order_relaxed);
  for (int i = 0; i < runs; ++i) {
    const auto start = std::chrono::steady_clock::now();
    work = operation(source);
    const auto finish = std::chrono::steady_clock::now();
    samples.push_back(std::chrono::duration<double, std::nano>(finish - start).count());
  }
  allocation_count.store(0, std::memory_order_relaxed);
  allocation_tracking.store(true, std::memory_order_relaxed);
  operation(source);
  allocation_tracking.store(false, std::memory_order_relaxed);
  allocations = allocation_count.load(std::memory_order_relaxed);
  std::sort(samples.begin(), samples.end());
  const auto percentile = [&](double fraction) {
    const std::size_t index = static_cast<std::size_t>(fraction * (samples.size() - 1));
    return samples[index];
  };
  const double mean = std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size();
  return {name, percentile(0.50), percentile(0.05), percentile(0.95), mean, work, allocations};
}

}  // namespace

int main(int argc, char** argv) {
  int runs = 30;
  int scale = 1;
  std::size_t generated_lines = 0;
  std::uint32_t seed = 0x7f4a7c15;
  std::string input_path;
  std::string output_path;
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::string flag = argv[i];
    if (flag == "--runs") runs = std::stoi(argv[i + 1]);
    else if (flag == "--scale") scale = std::stoi(argv[i + 1]);
    else if (flag == "--generated-lines") generated_lines = std::stoull(argv[i + 1]);
    else if (flag == "--seed") seed = static_cast<std::uint32_t>(std::stoul(argv[i + 1]));
    else if (flag == "--input") input_path = argv[i + 1];
    else if (flag == "--output") output_path = argv[i + 1];
  }
  if (runs <= 0 || scale <= 0 || input_path.empty() || output_path.empty()) {
    std::cerr << "usage: parser_bench --runs N --scale N [--generated-lines N --seed N]"
                 " --input FILE --output FILE\n";
    return 2;
  }
  std::ifstream input(input_path);
  if (!input) return 2;
  const std::string seed_source((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  const std::string source = generated_lines == 0 ? repeat_source(seed_source, scale)
                                                  : generate_source(generated_lines, seed);
  const std::vector<Sample> samples = {
      measure("line_scan", source, runs, parser::count_lines),
      measure("tokenize_reference", source, runs, parser::count_tokens_reference),
      measure("tokens_only", source, runs, parser::count_tokens),
      measure("reference_ast", source, runs, [](std::string_view value) {
        const parser::ParseResult result = parser::parse(value);
        return result.ok() ? result.nodes.size() : 0;
      }),
      measure("parallel_ast_4", source, runs, [](std::string_view value) {
        const parser::ParseResult result = parser::parse_parallel(value, 4);
        return result.ok() ? result.nodes.size() : 0;
      })};
  std::ofstream output(output_path);
  output << std::fixed << std::setprecision(2);
  output << "{\"schema\":2,\"label\":\"T1-mac\",\"runs\":" << runs
         << ",\"scale\":" << scale << ",\"generated_lines\":" << generated_lines
         << ",\"seed\":" << seed << ",\"bytes\":" << source.size() << ",\"samples\":[";
  for (std::size_t i = 0; i < samples.size(); ++i) {
    if (i != 0) output << ',';
    const Sample& sample = samples[i];
    output << "{\"name\":\"" << sample.name << "\",\"work\":" << sample.work
           << ",\"allocations\":" << sample.allocations
           << ",\"median_ns\":" << sample.median_ns << ",\"p05_ns\":" << sample.p05_ns
           << ",\"p95_ns\":" << sample.p95_ns << ",\"mean_ns\":" << sample.mean_ns << '}';
  }
  output << "]}\n";
  for (const Sample& sample : samples) {
    const double mb_per_second = source.size() / (sample.median_ns / 1e9) / 1e6;
    std::cout << sample.name << " median_ns=" << sample.median_ns << " p05_ns=" << sample.p05_ns
              << " p95_ns=" << sample.p95_ns << " allocations=" << sample.allocations
              << " MB/s=" << mb_per_second << '\n';
  }
}
