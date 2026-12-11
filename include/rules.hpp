#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace rules {

enum class ValueType { Bool, Number, String, Set, Unknown };
using StringSet = std::vector<std::string>;
using Value = std::variant<bool, double, std::string, StringSet>;
using Event = std::unordered_map<std::string, Value>;

enum class Decision { Allow, Review, Block };

struct Diagnostic {
  std::size_t line = 0;
  std::size_t column = 0;
  std::string message;
};

struct SchemaField {
  std::string name;
  ValueType type = ValueType::Unknown;
};

struct Schema {
  std::vector<SchemaField> fields;
  ValueType lookup(std::string_view name) const;
};

struct Program {
  struct Rule {
    Decision decision = Decision::Review;
    std::size_t expression = 0;
  };

  struct Expr {
    enum class Kind { Literal, Feature, Set, Group, Unary, Binary };
    Kind kind = Kind::Literal;
    ValueType type = ValueType::Unknown;
    std::string text;
    std::vector<std::size_t> children;
  };

  std::vector<Rule> rules;
  std::vector<Expr> expressions;
};

struct CompileResult {
  Program program;
  std::vector<Diagnostic> diagnostics;
  [[nodiscard]] bool ok() const { return diagnostics.empty(); }
};

CompileResult compile(std::string_view source, const Schema& schema);
Decision evaluate_tree(const Program& program, const Event& event);
std::string emit_mlir(const Program& program, const Schema& schema,
                      std::string_view function_name = "decide");

struct Instruction {
  enum class Op { PushBool, PushNumber, PushString, LoadFeature, MakeSet, InSet, Compare, Not, And, Or };
  Op op = Op::PushBool;
  std::string operand;
};

struct BytecodeRule {
  Decision decision = Decision::Review;
  std::vector<Instruction> code;
};

struct BytecodeProgram {
  std::vector<BytecodeRule> rules;
};

BytecodeProgram compile_bytecode(const Program& program);
Decision evaluate_bytecode(const BytecodeProgram& program, const Event& event);

std::string to_string(Decision decision);
std::string to_string(ValueType type);

}  // namespace rules
