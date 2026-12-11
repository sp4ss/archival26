#include "rules.hpp"

#include <cassert>
#include <iostream>

rules::Schema schema() {
  return {{{"amount", rules::ValueType::Number},
           {"country", rules::ValueType::String},
           {"risk.score", rules::ValueType::Number},
           {"merchant.category", rules::ValueType::String}}};
}

void test_compile_and_tree_eval() {
  const auto result = rules::compile(
      "block amount > 100 and country in [\"US\", \"CA\"];\n"
      "allow country = \"GB\";\n", schema());
  assert(result.ok());
  assert(result.program.rules.size() == 2);
  const rules::Event high_us{{"amount", 150.0}, {"country", std::string("US")}};
  const rules::Event low_gb{{"amount", 10.0}, {"country", std::string("GB")}};
  assert(rules::evaluate_tree(result.program, high_us) == rules::Decision::Block);
  assert(rules::evaluate_tree(result.program, low_gb) == rules::Decision::Allow);
  const auto bytecode = rules::compile_bytecode(result.program);
  assert(rules::evaluate_bytecode(bytecode, high_us) == rules::Decision::Block);
  assert(rules::evaluate_bytecode(bytecode, low_gb) == rules::Decision::Allow);
}

void test_type_errors() {
  const auto result = rules::compile("allow amount = country;\n", schema());
  assert(!result.ok());
  assert(!result.diagnostics.empty());
}

void test_unknown_field() {
  const auto result = rules::compile("allow missing = true;\n", schema());
  assert(!result.ok());
  assert(result.diagnostics.front().message.find("unknown field") != std::string::npos);
}

void test_unconditional_rule() {
  const auto result = rules::compile("review;\n", schema());
  assert(result.ok());
  assert(rules::evaluate_tree(result.program, {}) == rules::Decision::Review);
}

void test_malformed_event_fails_closed() {
  const auto result = rules::compile("block amount > 100;\n", schema());
  assert(result.ok());
  const rules::Event wrong_type{{"amount", std::string("not-a-number")}};
  assert(rules::evaluate_tree(result.program, wrong_type) == rules::Decision::Review);
  assert(rules::evaluate_bytecode(rules::compile_bytecode(result.program), wrong_type) ==
         rules::Decision::Review);
}

void test_mlir_emission() {
  const auto result = rules::compile("block amount > 100;\n", schema());
  assert(result.ok());
  const std::string mlir = rules::emit_mlir(result.program, schema());
  assert(mlir.find("func.func @decide") != std::string::npos);
  assert(mlir.find("arith.cmpf ogt") != std::string::npos);
  assert(mlir.find("func.return") != std::string::npos);
}

void test_t0_golden_decisions() {
  const auto result = rules::compile(
      "block amount > 100 and country in [\"US\", \"CA\"];\n"
      "review risk.score >= 7;\n"
      "allow merchant.category = \"book\";\n", schema());
  assert(result.ok());
  const std::vector<std::pair<rules::Event, rules::Decision>> golden = {
      {{{"amount", 150.0}, {"country", std::string("US")}, {"risk.score", 2.0},
        {"merchant.category", std::string("adult")}}, rules::Decision::Block},
      {{{"amount", 50.0}, {"country", std::string("GB")}, {"risk.score", 2.0},
        {"merchant.category", std::string("book")}}, rules::Decision::Allow},
      {{{"amount", 50.0}, {"country", std::string("GB")}, {"risk.score", 10.0},
        {"merchant.category", std::string("book")}}, rules::Decision::Review},
      {{{"amount", 50.0}, {"country", std::string("CA")}, {"risk.score", 2.0},
        {"merchant.category", std::string("adult")}}, rules::Decision::Review},
  };
  for (const auto& [event, expected] : golden) {
    assert(rules::evaluate_tree(result.program, event) == expected);
    assert(rules::evaluate_bytecode(rules::compile_bytecode(result.program), event) == expected);
  }
}

int main() {
  test_compile_and_tree_eval();
  test_type_errors();
  test_unknown_field();
  test_unconditional_rule();
  test_malformed_event_fails_closed();
  test_mlir_emission();
  test_t0_golden_decisions();
  std::cout << "rules tests: ok\n";
}
