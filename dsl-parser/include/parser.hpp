#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace parser {

enum class NodeKind {
  Statement,
  Identifier,
  Number,
  String,
  Boolean,
  Set,
  Unary,
  Binary,
  Group
};

struct Node {
  NodeKind kind = NodeKind::Identifier;
  std::string text;
  std::size_t child_start = 0;
  std::size_t child_count = 0;
};

struct ParseError {
  std::size_t line = 0;
  std::size_t column = 0;
  std::string message;
};

struct ParseResult {
  std::vector<Node> nodes;
  std::vector<std::size_t> child_indices;
  std::vector<std::size_t> roots;
  std::vector<ParseError> errors;

  [[nodiscard]] bool ok() const { return errors.empty(); }
};

struct ParseOptions {
  // Protect services that parse caller-controlled documents.
  std::size_t max_source_bytes = 64U * 1024U * 1024U;
};

ParseResult parse(std::string_view source);
ParseResult parse(std::string_view source, const ParseOptions& options);
ParseResult parse_parallel(std::string_view source, std::size_t workers);
std::string print(const ParseResult& result);
std::size_t count_lines(std::string_view source);
std::size_t count_tokens(std::string_view source);
std::size_t count_tokens_reference(std::string_view source);

}  // namespace parser
