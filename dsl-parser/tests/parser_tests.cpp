#include "parser.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>

std::uint32_t next_random(std::uint32_t& state) {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}

void test_round_trip() {
  const std::string source =
      "allow amount > 100 and country in [\"US\", \"CA\"];\n"
      "review not (risk.score >= 7);\n";
  const parser::ParseResult first = parser::parse(source);
  assert(first.ok());
  const std::string canonical = parser::print(first);
  const parser::ParseResult second = parser::parse(canonical);
  assert(second.ok());
  assert(parser::print(second) == canonical);
  assert(first.roots.size() == 2);
  const parser::ParseResult parallel = parser::parse_parallel(source, 2);
  assert(parallel.ok());
  assert(parser::print(parallel) == canonical);
}

void test_blank_lines_and_numbers() {
  const parser::ParseResult result = parser::parse("block amount <= -1.5\n\nallow true\n");
  assert(result.ok());
  assert(result.roots.size() == 2);
}

void test_invalid_input() {
  const parser::ParseResult result = parser::parse("allow [\"US\"\n");
  assert(!result.ok());
  assert(!result.errors.empty());
}

void test_resource_limit() {
  parser::ParseOptions options;
  options.max_source_bytes = 8;
  const parser::ParseResult result = parser::parse("allow true\n", options);
  assert(!result.ok());
  assert(result.errors.front().message == "source exceeds configured size limit");
}

void test_seeded_differential_round_trip() {
  std::uint32_t state = 0x7f4a7c15;
  for (int i = 0; i < 1000; ++i) {
    const int amount = static_cast<int>(next_random(state) % 10000);
    const char* action = (next_random(state) & 1) == 0 ? "allow" : "review";
    const char* country = (next_random(state) & 1) == 0 ? "US" : "GB";
    const std::string source = std::string(action) + " amount > " + std::to_string(amount) +
                               " and country in [\"" + country + "\", \"CA\"];\n";
    const parser::ParseResult first = parser::parse(source);
    assert(first.ok());
    const std::string canonical = parser::print(first);
    const parser::ParseResult second = parser::parse(canonical);
    assert(second.ok());
    assert(parser::print(second) == canonical);
  }
}

void test_seeded_mutation_fuzz() {
  const std::string seed = "allow amount > 100 and country in [\"US\", \"CA\"];\n";
  std::uint32_t state = 0x1b873593;
  constexpr std::string_view mutations = " abcdefghijklmnopqrstuvwxyz0123456789[](),;=!<>\"\\\n";
  for (int iteration = 0; iteration < 10000; ++iteration) {
    std::string input = seed;
    const std::size_t position = next_random(state) % input.size();
    input[position] = mutations[next_random(state) % mutations.size()];
    const parser::ParseResult result = parser::parse(input);
    if (result.ok()) {
      const std::string canonical = parser::print(result);
      assert(parser::parse(canonical).ok());
    }
  }
}

int main() {
  test_round_trip();
  test_blank_lines_and_numbers();
  test_invalid_input();
  test_resource_limit();
  test_seeded_differential_round_trip();
  test_seeded_mutation_fuzz();
  std::cout << "parser tests: ok\n";
}
