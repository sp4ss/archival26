#include "rules.hpp"

#include <cstdint>
#include <iomanip>
#include <sstream>

namespace rules {
namespace {

struct Emitter {
  const Program& program;
  const Schema& schema;
  std::ostringstream out;
  std::size_t next_value = 0;

  std::string value() { return "%v" + std::to_string(next_value++); }

  static std::uint64_t hash_string(std::string_view text) {
    std::uint64_t hash = 14695981039346656037ull;
    for (const unsigned char ch : text) {
      hash ^= ch;
      hash *= 1099511628211ull;
    }
    return hash & 0x7fffffffffffffffull;
  }

  std::string field(std::string_view name) const {
    if (schema.lookup(name) == ValueType::Number) {
      if (name == "amount") return "%amount";
      if (name == "risk.score") return "%risk_score";
    }
    if (name == "country") return "%country";
    if (name == "merchant.category") return "%merchant_category";
    if (name == "customer.id") return "%customer_id";
    return "%missing";
  }

  std::string number_constant(std::string_view text) {
    const std::string result = value();
    std::string literal(text);
    if (literal.find_first_of(".eE") == std::string::npos) literal += ".0";
    out << "  " << result << " = arith.constant " << literal << " : f64\n";
    return result;
  }

  std::string string_constant(std::string_view text) {
    const std::string result = value();
    out << "  " << result << " = arith.constant " << hash_string(text) << " : i64\n";
    return result;
  }

  std::string emit(std::size_t index) {
    const auto& expression = program.expressions[index];
    if (expression.kind == Program::Expr::Kind::Feature) return field(expression.text);
    if (expression.kind == Program::Expr::Kind::Group)
      return emit(expression.children.front());
    if (expression.kind == Program::Expr::Kind::Literal) {
      if (expression.type == ValueType::Bool) {
        const std::string result = value();
        out << "  " << result << " = arith.constant " << (expression.text == "true" ? 1 : 0)
            << " : i1\n";
        return result;
      }
      if (expression.type == ValueType::Number) return number_constant(expression.text);
      return string_constant(expression.text);
    }
    if (expression.kind == Program::Expr::Kind::Set) {
      // Sets are lowered by the `in` case below. This value is never materialized.
      return "%unused_set";
    }
    if (expression.kind == Program::Expr::Kind::Unary) {
      const std::string child = emit(expression.children.front());
      const std::string result = value();
      out << "  " << result << " = arith.xori " << child << ", %true : i1\n";
      return result;
    }
    const std::string left = emit(expression.children[0]);
    if (expression.text == "in") {
      const auto& set = program.expressions[expression.children[1]];
      std::string result;
      for (const std::size_t item : set.children) {
        const std::string right = emit(item);
        const std::string comparison = value();
        out << "  " << comparison << " = arith.cmpi eq, " << left << ", " << right << " : i64\n";
        if (result.empty()) result = comparison;
        else {
          const std::string joined = value();
          out << "  " << joined << " = arith.ori " << result << ", " << comparison << " : i1\n";
          result = joined;
        }
      }
      if (result.empty()) {
        result = value();
        out << "  " << result << " = arith.constant 0 : i1\n";
      }
      return result;
    }
    const std::string right = emit(expression.children[1]);
    const std::string result = value();
    if (expression.text == "and" || expression.text == "or") {
      out << "  " << result << " = arith." << (expression.text == "and" ? "andi" : "ori")
          << " " << left << ", " << right << " : i1\n";
      return result;
    }
    if (schema.lookup(expression.text) == ValueType::Number) {
      // Unreachable for normal expressions. Comparison type is selected from the left operand.
    }
    const auto left_expr = program.expressions[expression.children[0]];
    if (left_expr.type == ValueType::Number) {
      const char* predicate = expression.text == "=" ? "oeq" : expression.text == "!=" ? "one"
                              : expression.text == "<" ? "olt" : expression.text == "<=" ? "ole"
                              : expression.text == ">" ? "ogt" : "oge";
      out << "  " << result << " = arith.cmpf " << predicate << ", " << left << ", " << right << " : f64\n";
    } else {
      const char* predicate = expression.text == "=" ? "eq" : "ne";
      out << "  " << result << " = arith.cmpi " << predicate << ", " << left << ", " << right << " : i64\n";
    }
    return result;
  }

  void emit_module(std::string_view function_name) {
    out << "module {\n";
    out << "  func.func @" << function_name
        << "(%amount: f64, %risk_score: f64, %country: i64, %merchant_category: i64, %customer_id: i64) -> i32 attributes {llvm.emit_c_interface} {\n";
    const std::string true_value = "%true";
    out << "  " << true_value << " = arith.constant 1 : i1\n";
    std::vector<std::string> conditions;
    for (const auto& rule : program.rules) conditions.push_back(emit(rule.expression));
    for (std::size_t i = 0; i < program.rules.size(); ++i) {
      out << "    cf.cond_br " << conditions[i] << ", ^rule" << i << ", ^next" << i << "\n";
      out << "  ^rule" << i << ":\n";
      const int decision = program.rules[i].decision == Decision::Allow ? 0
                         : program.rules[i].decision == Decision::Review ? 1 : 2;
      out << "    %decision" << i << " = arith.constant " << decision << " : i32\n"
          << "    func.return %decision" << i << " : i32\n";
      out << "  ^next" << i << ":\n";
    }
    out << "    %default = arith.constant 1 : i32\n"
        << "    func.return %default : i32\n"
        << "  }\n}\n";
  }
};

}  // namespace

std::string emit_mlir(const Program& program, const Schema& schema, std::string_view function_name) {
  Emitter emitter{program, schema, {}, 0};
  emitter.emit_module(function_name);
  return emitter.out.str();
}

}  // namespace rules
