#include "rules.hpp"

#include "parser.hpp"

#include <charconv>
#include <cstdlib>
#include <algorithm>
#include <limits>
#include <sstream>

namespace rules {
namespace {

using Node = parser::Node;

const Node& node(const parser::ParseResult& parsed, std::size_t index) {
  return parsed.nodes[index];
}

std::vector<std::size_t> children(const parser::ParseResult& parsed, const Node& current) {
  return {parsed.child_indices.begin() + static_cast<std::ptrdiff_t>(current.child_start),
          parsed.child_indices.begin() + static_cast<std::ptrdiff_t>(current.child_start + current.child_count)};
}

void diagnostic(std::vector<Diagnostic>& out, const parser::ParseError& error,
                std::string message) {
  out.push_back({error.line, error.column, std::move(message)});
}

ValueType literal_type(const Node& current) {
  switch (current.kind) {
    case parser::NodeKind::Boolean: return ValueType::Bool;
    case parser::NodeKind::Number: return ValueType::Number;
    case parser::NodeKind::String: return ValueType::String;
    case parser::NodeKind::Set: return ValueType::Set;
    default: return ValueType::Unknown;
  }
}

std::size_t type_expression(const parser::ParseResult& parsed, std::size_t index,
                            const Schema& schema, Program& program,
                            std::vector<Diagnostic>& diagnostics) {
  const Node& current = node(parsed, index);
  Program::Expr expression;
  expression.text = current.text;
  const auto child_indices = children(parsed, current);
  expression.children.clear();

  switch (current.kind) {
    case parser::NodeKind::Boolean:
    case parser::NodeKind::Number:
    case parser::NodeKind::String:
    case parser::NodeKind::Set:
      expression.kind = current.kind == parser::NodeKind::Set ? Program::Expr::Kind::Set
                                                                : Program::Expr::Kind::Literal;
      expression.type = literal_type(current);
      for (const std::size_t child : child_indices)
        expression.children.push_back(type_expression(parsed, child, schema, program, diagnostics));
      break;
    case parser::NodeKind::Identifier:
      expression.kind = Program::Expr::Kind::Feature;
      expression.type = schema.lookup(current.text);
      if (expression.type == ValueType::Unknown) {
        diagnostics.push_back({0, 0, "unknown field: " + current.text});
      }
      break;
    case parser::NodeKind::Group:
      expression.kind = Program::Expr::Kind::Group;
      expression.children.push_back(type_expression(parsed, child_indices.at(0), schema, program, diagnostics));
      expression.type = program.expressions[expression.children.front()].type;
      break;
    case parser::NodeKind::Unary: {
      expression.kind = Program::Expr::Kind::Unary;
      expression.children.push_back(type_expression(parsed, child_indices.at(0), schema, program, diagnostics));
      const ValueType child_type = program.expressions[expression.children.front()].type;
      expression.type = ValueType::Bool;
      if (current.text == "not" && child_type != ValueType::Bool)
        diagnostics.push_back({0, 0, "not requires a boolean operand"});
      break;
    }
    case parser::NodeKind::Binary: {
      expression.kind = Program::Expr::Kind::Binary;
      expression.children.push_back(type_expression(parsed, child_indices.at(0), schema, program, diagnostics));
      expression.children.push_back(type_expression(parsed, child_indices.at(1), schema, program, diagnostics));
      const ValueType left = program.expressions[expression.children[0]].type;
      const ValueType right = program.expressions[expression.children[1]].type;
      if (current.text == "and" || current.text == "or") {
        expression.type = ValueType::Bool;
        if (left != ValueType::Bool || right != ValueType::Bool)
          diagnostics.push_back({0, 0, current.text + " requires boolean operands"});
      } else if (current.text == "in") {
        expression.type = ValueType::Bool;
        if (right != ValueType::Set)
          diagnostics.push_back({0, 0, "in requires a set on the right-hand side"});
      } else {
        expression.type = ValueType::Bool;
        if (left == ValueType::Unknown || right == ValueType::Unknown || left != right)
          diagnostics.push_back({0, 0, "comparison operands must have the same known type"});
      }
      break;
    }
    case parser::NodeKind::Statement:
      return static_cast<std::size_t>(-1);
  }
  const std::size_t expression_index = program.expressions.size();
  program.expressions.push_back(std::move(expression));
  return expression_index;
}

Decision parse_decision(std::string_view action) {
  if (action == "allow") return Decision::Allow;
  if (action == "block") return Decision::Block;
  return Decision::Review;
}

bool as_bool(const Value& value) {
  return std::get<bool>(value);
}

Value eval_expr(const Program& program, std::size_t index, const Event& event) {
  const Program::Expr& expression = program.expressions[index];
  switch (expression.kind) {
    case Program::Expr::Kind::Literal:
      if (expression.type == ValueType::Bool) return expression.text == "true";
      if (expression.type == ValueType::Number) return std::strtod(expression.text.c_str(), nullptr);
      return expression.text;
    case Program::Expr::Kind::Feature: {
      const auto found = event.find(expression.text);
      return found == event.end() ? Value(false) : found->second;
    }
    case Program::Expr::Kind::Set: {
      StringSet values;
      for (const std::size_t child : expression.children) {
        const Value value = eval_expr(program, child, event);
        values.push_back(std::get<std::string>(value));
      }
      return values;
    }
    case Program::Expr::Kind::Group:
      return eval_expr(program, expression.children.front(), event);
    case Program::Expr::Kind::Unary:
      return !as_bool(eval_expr(program, expression.children.front(), event));
    case Program::Expr::Kind::Binary: {
      const Value left = eval_expr(program, expression.children[0], event);
      if (expression.text == "and" && !as_bool(left)) return false;
      if (expression.text == "or" && as_bool(left)) return true;
      const Value right = eval_expr(program, expression.children[1], event);
      if (expression.text == "and") return as_bool(left) && as_bool(right);
      if (expression.text == "or") return as_bool(left) || as_bool(right);
      if (expression.text == "in") {
        const auto& values = std::get<StringSet>(right);
        return std::find(values.begin(), values.end(), std::get<std::string>(left)) != values.end();
      }
      if (expression.text == "=") return left == right;
      if (expression.text == "!=") return left != right;
      const double l = std::get<double>(left), r = std::get<double>(right);
      if (expression.text == "<") return l < r;
      if (expression.text == "<=") return l <= r;
      if (expression.text == ">") return l > r;
      return l >= r;
    }
  }
  return false;
}

void emit_expr(const Program& program, std::size_t index, std::vector<Instruction>& code) {
  const auto& expression = program.expressions[index];
  if (expression.kind == Program::Expr::Kind::Feature) {
    code.push_back({Instruction::Op::LoadFeature, expression.text});
    return;
  }
  if (expression.kind == Program::Expr::Kind::Literal) {
    const auto op = expression.type == ValueType::Bool ? Instruction::Op::PushBool
               : expression.type == ValueType::Number ? Instruction::Op::PushNumber
                                                       : Instruction::Op::PushString;
    code.push_back({op, expression.text});
    return;
  }
  if (expression.kind == Program::Expr::Kind::Group) {
    emit_expr(program, expression.children.front(), code);
    return;
  }
  if (expression.kind == Program::Expr::Kind::Set) {
    for (const std::size_t child : expression.children) emit_expr(program, child, code);
    code.push_back({Instruction::Op::MakeSet, std::to_string(expression.children.size())});
    return;
  }
  for (const std::size_t child : expression.children) emit_expr(program, child, code);
  if (expression.kind == Program::Expr::Kind::Unary) code.push_back({Instruction::Op::Not, {}});
  if (expression.kind == Program::Expr::Kind::Binary) {
    const auto op = expression.text == "and" ? Instruction::Op::And
               : expression.text == "or" ? Instruction::Op::Or
               : expression.text == "in" ? Instruction::Op::InSet : Instruction::Op::Compare;
    code.push_back({op, expression.text});
  }
}

}  // namespace

ValueType Schema::lookup(std::string_view name) const {
  for (const auto& field : fields) if (field.name == name) return field.type;
  return ValueType::Unknown;
}

CompileResult compile(std::string_view source, const Schema& schema) {
  CompileResult result;
  const parser::ParseResult parsed = parser::parse(source);
  for (const auto& error : parsed.errors) diagnostic(result.diagnostics, error, error.message);
  if (!result.diagnostics.empty()) return result;

  for (const std::size_t root : parsed.roots) {
    const Node& statement = node(parsed, root);
    const auto statement_children = children(parsed, statement);
    const Node& action = node(parsed, statement_children.front());
    if (action.text != "allow" && action.text != "review" && action.text != "block") {
      result.diagnostics.push_back({0, 0, "unknown decision: " + action.text});
      continue;
    }
    const std::size_t expression = result.program.expressions.size();
    if (statement_children.size() == 1) {
      result.program.expressions.push_back({Program::Expr::Kind::Literal, ValueType::Bool, "true", {}});
    } else {
      result.program.rules.push_back({parse_decision(action.text),
                                      type_expression(parsed, statement_children[1], schema,
                                                      result.program, result.diagnostics)});
      continue;
    }
    result.program.rules.push_back({parse_decision(action.text), expression});
  }
  return result;
}

Decision evaluate_tree(const Program& program, const Event& event) {
  try {
    for (const auto& rule : program.rules)
      if (as_bool(eval_expr(program, rule.expression, event))) return rule.decision;
  } catch (const std::exception&) {
    // Events cross a process boundary in production. A malformed or stale
    // event must fail closed instead of terminating the evaluator.
    return Decision::Review;
  }
  return Decision::Review;
}

BytecodeProgram compile_bytecode(const Program& program) {
  BytecodeProgram bytecode;
  for (const auto& rule : program.rules) {
    BytecodeRule output{rule.decision, {}};
    emit_expr(program, rule.expression, output.code);
    bytecode.rules.push_back(std::move(output));
  }
  return bytecode;
}

Decision evaluate_bytecode(const BytecodeProgram& program, const Event& event) {
  try {
    for (const auto& rule : program.rules) {
    std::vector<Value> stack;
    for (const auto& instruction : rule.code) {
      switch (instruction.op) {
        case Instruction::Op::PushBool: stack.push_back(instruction.operand == "true"); break;
        case Instruction::Op::PushNumber: stack.push_back(std::strtod(instruction.operand.c_str(), nullptr)); break;
        case Instruction::Op::PushString: stack.push_back(instruction.operand); break;
        case Instruction::Op::LoadFeature: {
          const auto found = event.find(instruction.operand);
          stack.push_back(found == event.end() ? Value(false) : found->second);
          break;
        }
        case Instruction::Op::MakeSet: {
          StringSet set;
          const auto count = static_cast<std::size_t>(std::stoull(instruction.operand));
          const auto start = stack.size() - count;
          for (std::size_t i = start; i < stack.size(); ++i) set.push_back(std::get<std::string>(stack[i]));
          stack.resize(start);
          stack.push_back(std::move(set));
          break;
        }
        case Instruction::Op::Not: {
          const bool value = as_bool(stack.back());
          stack.back() = !value;
          break;
        }
        case Instruction::Op::And:
        case Instruction::Op::Or: {
          const bool right = as_bool(stack.back()); stack.pop_back();
          const bool left = as_bool(stack.back()); stack.back() = instruction.op == Instruction::Op::And ? left && right : left || right;
          break;
        }
        case Instruction::Op::InSet: {
          const StringSet values = std::get<StringSet>(stack.back()); stack.pop_back();
          const auto left = std::get<std::string>(stack.back());
          stack.back() = std::find(values.begin(), values.end(), left) != values.end();
          break;
        }
        case Instruction::Op::Compare: {
          const Value right = stack.back(); stack.pop_back();
          const Value left = stack.back(); stack.back() = false;
          if (instruction.operand == "=") stack.back() = left == right;
          else if (instruction.operand == "!=") stack.back() = left != right;
          else {
            const double l = std::get<double>(left), r = std::get<double>(right);
            if (instruction.operand == "<") stack.back() = l < r;
            else if (instruction.operand == "<=") stack.back() = l <= r;
            else if (instruction.operand == ">") stack.back() = l > r;
            else stack.back() = l >= r;
          }
          break;
        }
      }
    }
    if (!stack.empty() && as_bool(stack.back())) return rule.decision;
    }
  } catch (const std::exception&) {
    return Decision::Review;
  }
  return Decision::Review;
}

std::string to_string(Decision decision) {
  if (decision == Decision::Allow) return "allow";
  if (decision == Decision::Block) return "block";
  return "review";
}

std::string to_string(ValueType type) {
  if (type == ValueType::Bool) return "bool";
  if (type == ValueType::Number) return "number";
  if (type == ValueType::String) return "string";
  if (type == ValueType::Set) return "set";
  return "unknown";
}

}  // namespace rules
