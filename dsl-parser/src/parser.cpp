#include "parser.hpp"

#include <cctype>
#include <cstdint>
#include <future>
#include <sstream>
#include <utility>

#if defined(__aarch64__)
#include <arm_neon.h>
#elif defined(__AVX2__)
#include <immintrin.h>
#endif

namespace parser {
namespace {

enum class TokenKind { Identifier, Number, String, Operator, Newline, End };

struct Token {
  TokenKind kind;
  std::string text;
  std::size_t line;
  std::size_t column;
};

bool is_identifier_start(char ch) {
  return std::isalpha(static_cast<unsigned char>(ch)) != 0 || ch == '_';
}

bool is_identifier_char(char ch) {
  return std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_' || ch == '.';
}

std::vector<Token> lex(std::string_view source, std::vector<ParseError>& errors) {
  std::vector<Token> tokens;
  tokens.reserve(source.size() / 3 + 1);
  std::size_t index = 0;
  std::size_t line = 1;
  std::size_t column = 1;
  while (index < source.size()) {
    const char ch = source[index];
    if (ch == ' ' || ch == '\t' || ch == '\r') {
      ++index;
      ++column;
      continue;
    }
    if (ch == '\n') {
      tokens.push_back({TokenKind::Newline, "\\n", line, column});
      ++index;
      ++line;
      column = 1;
      continue;
    }
    if (is_identifier_start(ch)) {
      const std::size_t start = index;
      const std::size_t start_column = column;
      while (index < source.size() && is_identifier_char(source[index])) {
        ++index;
        ++column;
      }
      tokens.push_back({TokenKind::Identifier, std::string(source.substr(start, index - start)), line,
                        start_column});
      continue;
    }
    if (std::isdigit(static_cast<unsigned char>(ch)) != 0 ||
        (ch == '-' && index + 1 < source.size() &&
         std::isdigit(static_cast<unsigned char>(source[index + 1])) != 0)) {
      const std::size_t start = index;
      const std::size_t start_column = column;
      ++index;
      ++column;
      while (index < source.size() &&
             std::isdigit(static_cast<unsigned char>(source[index])) != 0) {
        ++index;
        ++column;
      }
      if (index < source.size() && source[index] == '.') {
        ++index;
        ++column;
        while (index < source.size() &&
               std::isdigit(static_cast<unsigned char>(source[index])) != 0) {
          ++index;
          ++column;
        }
      }
      tokens.push_back({TokenKind::Number, std::string(source.substr(start, index - start)), line,
                        start_column});
      continue;
    }
    if (ch == '"') {
      const std::size_t start_column = column;
      ++index;
      ++column;
      std::string value;
      bool closed = false;
      while (index < source.size() && source[index] != '\n') {
        if (source[index] == '"') {
          closed = true;
          ++index;
          ++column;
          break;
        }
        if (source[index] == '\\' && index + 1 < source.size()) {
          value.push_back(source[index]);
          value.push_back(source[index + 1]);
          index += 2;
          column += 2;
          continue;
        }
        value.push_back(source[index]);
        ++index;
        ++column;
      }
      if (!closed) {
        errors.push_back({line, start_column, "unterminated string literal"});
      } else {
        tokens.push_back({TokenKind::String, std::move(value), line, start_column});
      }
      continue;
    }
    const std::size_t start_column = column;
    std::string op(1, ch);
    if (index + 1 < source.size() &&
        (source.substr(index, 2) == "!=" || source.substr(index, 2) == "<=" ||
         source.substr(index, 2) == ">=")) {
      op = std::string(source.substr(index, 2));
      ++index;
      ++column;
    }
    if (std::string_view("()[],;=<>!").find(ch) == std::string_view::npos) {
      errors.push_back({line, start_column, "unexpected character"});
    } else {
      tokens.push_back({TokenKind::Operator, std::move(op), line, start_column});
    }
    ++index;
    ++column;
  }
  tokens.push_back({TokenKind::End, {}, line, column});
  return tokens;
}

std::size_t count_tokens_fast(std::string_view source) {
  std::size_t count = 0;
  std::size_t index = 0;
  while (index < source.size()) {
    const char ch = source[index];
    if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
      ++index;
      continue;
    }
    ++count;
    if (is_identifier_start(ch)) {
      ++index;
      while (index < source.size() && is_identifier_char(source[index])) ++index;
      continue;
    }
    if (std::isdigit(static_cast<unsigned char>(ch)) != 0 ||
        (ch == '-' && index + 1 < source.size() &&
         std::isdigit(static_cast<unsigned char>(source[index + 1])) != 0)) {
      ++index;
      while (index < source.size() &&
             std::isdigit(static_cast<unsigned char>(source[index])) != 0) ++index;
      if (index < source.size() && source[index] == '.') {
        ++index;
        while (index < source.size() &&
               std::isdigit(static_cast<unsigned char>(source[index])) != 0) ++index;
      }
      continue;
    }
    if (ch == '"') {
      ++index;
      while (index < source.size() && source[index] != '"' && source[index] != '\n') {
        if (source[index] == '\\' && index + 1 < source.size()) index += 2;
        else ++index;
      }
      if (index < source.size() && source[index] == '"') ++index;
      continue;
    }
    ++index;
    if (index < source.size() &&
        ((ch == '!' && source[index] == '=') || (ch == '<' && source[index] == '=') ||
         (ch == '>' && source[index] == '='))) {
      ++index;
    }
  }
  return count;
}

class Parser {
 public:
  Parser(std::vector<Token> tokens, ParseResult& result)
      : tokens_(std::move(tokens)), result_(result) {}

  void parse_file() {
    while (!at(TokenKind::End)) {
      if (match(TokenKind::Newline)) {
        continue;
      }
      const std::size_t root = parse_statement();
      if (root != npos) {
        result_.roots.push_back(root);
      }
      if (!match(TokenKind::Newline) && !at(TokenKind::End)) {
        error(current(), "expected end of line");
        recover_line();
      }
    }
  }

 private:
  static constexpr std::size_t npos = static_cast<std::size_t>(-1);

  const Token& current() const { return tokens_[position_]; }
  bool at(TokenKind kind) const { return current().kind == kind; }
  bool at(std::string_view text) const { return current().text == text; }

  bool match(TokenKind kind) {
    if (!at(kind)) return false;
    ++position_;
    return true;
  }

  bool match(std::string_view text) {
    if (!at(text)) return false;
    ++position_;
    return true;
  }

  void error(const Token& token, std::string message) {
    result_.errors.push_back({token.line, token.column, std::move(message)});
  }

  void recover_line() {
    while (!at(TokenKind::Newline) && !at(TokenKind::End)) ++position_;
    match(TokenKind::Newline);
  }

  std::size_t add(NodeKind kind, std::string text, std::vector<std::size_t> children = {}) {
    const std::size_t child_start = result_.child_indices.size();
    result_.child_indices.insert(result_.child_indices.end(), children.begin(), children.end());
    result_.nodes.push_back({kind, std::move(text), child_start, children.size()});
    return result_.nodes.size() - 1;
  }

  std::size_t parse_statement() {
    if (!at(TokenKind::Identifier)) {
      error(current(), "expected statement action");
      recover_line();
      return npos;
    }
    const std::string action = current().text;
    ++position_;
    std::vector<std::size_t> children;
    children.push_back(add(NodeKind::Identifier, action));
    if (!at(TokenKind::Newline) && !at(TokenKind::End) && !at(";")) {
      children.push_back(parse_expression());
    }
    match(";");
    return add(NodeKind::Statement, {}, std::move(children));
  }

  std::size_t parse_expression() { return parse_disjunction(); }

  std::size_t parse_disjunction() {
    std::size_t left = parse_conjunction();
    while (at("or")) {
      ++position_;
      left = add(NodeKind::Binary, "or", {left, parse_conjunction()});
    }
    return left;
  }

  std::size_t parse_conjunction() {
    std::size_t left = parse_unary();
    while (at("and")) {
      ++position_;
      left = add(NodeKind::Binary, "and", {left, parse_unary()});
    }
    return left;
  }

  std::size_t parse_unary() {
    if (match("not")) return add(NodeKind::Unary, "not", {parse_comparison()});
    return parse_comparison();
  }

  std::size_t parse_comparison() {
    std::size_t left = parse_primary();
    if (is_comparison_operator()) {
      const std::string op = current().text;
      ++position_;
      left = add(NodeKind::Binary, op, {left, parse_primary()});
    }
    return left;
  }

  bool is_comparison_operator() const {
    return at("=") || at("!=") || at("<") || at("<=") || at(">") || at(">=") || at("in");
  }

  std::size_t parse_primary() {
    if (at(TokenKind::Identifier)) {
      const std::string value = current().text;
      ++position_;
      if (value == "true" || value == "false") return add(NodeKind::Boolean, value);
      return add(NodeKind::Identifier, value);
    }
    if (at(TokenKind::Number)) {
      const std::string value = current().text;
      ++position_;
      return add(NodeKind::Number, value);
    }
    if (at(TokenKind::String)) {
      const std::string value = current().text;
      ++position_;
      return add(NodeKind::String, value);
    }
    if (match("[")) {
      std::vector<std::size_t> children;
      if (!at("]")) {
        children.push_back(parse_primary());
        while (match(",")) children.push_back(parse_primary());
      }
      if (!match("]")) error(current(), "expected ]");
      return add(NodeKind::Set, {}, std::move(children));
    }
    if (match("(")) {
      const std::size_t child = parse_expression();
      if (!match(")")) error(current(), "expected )");
      return add(NodeKind::Group, {}, {child});
    }
    error(current(), "expected value");
    if (!at(TokenKind::Newline) && !at(TokenKind::End)) ++position_;
    return add(NodeKind::Identifier, "<error>");
  }

  std::vector<Token> tokens_;
  ParseResult& result_;
  std::size_t position_ = 0;
};

void print_node(const ParseResult& result, std::size_t index, std::ostringstream& output) {
  const Node& node = result.nodes[index];
  switch (node.kind) {
    case NodeKind::Statement:
      print_node(result, result.child_indices[node.child_start], output);
      if (node.child_count > 1) {
        output << " ";
        print_node(result, result.child_indices[node.child_start + 1], output);
      }
      output << ";";
      break;
    case NodeKind::Identifier:
    case NodeKind::Number:
    case NodeKind::Boolean:
      output << node.text;
      break;
    case NodeKind::String:
      output << '"' << node.text << '"';
      break;
    case NodeKind::Set:
      output << '[';
      for (std::size_t i = 0; i < node.child_count; ++i) {
        if (i != 0) output << ", ";
        print_node(result, result.child_indices[node.child_start + i], output);
      }
      output << ']';
      break;
    case NodeKind::Unary:
      output << node.text << " ";
      print_node(result, result.child_indices[node.child_start], output);
      break;
    case NodeKind::Binary:
      output << '(';
      print_node(result, result.child_indices[node.child_start], output);
      output << ' ' << node.text << ' ';
      print_node(result, result.child_indices[node.child_start + 1], output);
      output << ')';
      break;
    case NodeKind::Group:
      print_node(result, result.child_indices[node.child_start], output);
      break;
  }
}

}  // namespace

ParseResult parse(std::string_view source) {
  return parse(source, ParseOptions{});
}

ParseResult parse(std::string_view source, const ParseOptions& options) {
  ParseResult result;
  if (source.size() > options.max_source_bytes) {
    result.errors.push_back({1, 1, "source exceeds configured size limit"});
    return result;
  }
  result.nodes.reserve(source.size() / 4 + 1);
  result.child_indices.reserve(source.size() / 4 + 1);
  result.roots.reserve(count_lines(source));
  std::vector<Token> tokens = lex(source, result.errors);
  if (result.errors.empty()) Parser(std::move(tokens), result).parse_file();
  return result;
}

ParseResult parse_parallel(std::string_view source, std::size_t workers) {
  if (source.empty() || workers <= 1) return parse(source);
  const std::size_t line_count = count_lines(source);
  const std::size_t chunk_count = std::min(workers, line_count);
  if (chunk_count <= 1) return parse(source);
  std::vector<std::pair<std::size_t, std::size_t>> ranges;
  ranges.reserve(chunk_count);
  std::size_t start = 0;
  for (std::size_t chunk = 0; chunk < chunk_count; ++chunk) {
    const std::size_t remaining_chunks = chunk_count - chunk;
    std::size_t end = source.size();
    if (remaining_chunks > 1) {
      const std::size_t target = start + (source.size() - start) / remaining_chunks;
      end = source.find('\n', target);
      if (end == std::string_view::npos) end = source.size();
      else ++end;
    }
    ranges.emplace_back(start, end);
    start = end;
  }
  std::vector<std::future<ParseResult>> futures;
  futures.reserve(ranges.size());
  for (const auto [begin, end] : ranges) {
    futures.push_back(std::async(std::launch::async, [source, begin, end] {
      return parse(source.substr(begin, end - begin));
    }));
  }
  ParseResult merged;
  merged.nodes.reserve(source.size() / 4 + 1);
  merged.child_indices.reserve(source.size() / 4 + 1);
  merged.roots.reserve(line_count);
  std::size_t line_offset = 0;
  for (std::size_t chunk = 0; chunk < futures.size(); ++chunk) {
    ParseResult part = futures[chunk].get();
    const std::size_t node_offset = merged.nodes.size();
    const std::size_t child_offset = merged.child_indices.size();
    for (Node& node : part.nodes) {
      node.child_start += child_offset;
      merged.nodes.push_back(std::move(node));
    }
    for (const std::size_t child : part.child_indices) merged.child_indices.push_back(child + node_offset);
    for (const std::size_t root : part.roots) merged.roots.push_back(root + node_offset);
    for (ParseError error : part.errors) {
      error.line += line_offset;
      merged.errors.push_back(std::move(error));
    }
    const auto [begin, end] = ranges[chunk];
    line_offset += count_lines(source.substr(begin, end - begin));
    if (end > begin && source[end - 1] == '\n') --line_offset;
  }
  return merged;
}

std::string print(const ParseResult& result) {
  std::ostringstream output;
  for (std::size_t i = 0; i < result.roots.size(); ++i) {
    if (i != 0) output << '\n';
    print_node(result, result.roots[i], output);
  }
  if (!result.roots.empty()) output << '\n';
  return output.str();
}

std::size_t count_lines(std::string_view source) {
  if (source.empty()) return 0;
  std::size_t newline_count = 0;
#if defined(__aarch64__)
  const uint8x16_t newline = vdupq_n_u8(static_cast<uint8_t>('\n'));
  std::size_t index = 0;
  for (; index + 16 <= source.size(); index += 16) {
    const uint8x16_t bytes = vld1q_u8(reinterpret_cast<const uint8_t*>(source.data() + index));
    const uint8x16_t matches = vceqq_u8(bytes, newline);
    const uint8x16_t bits = vshrq_n_u8(matches, 7);
    newline_count += vaddlv_u8(vget_low_u8(bits)) + vaddlv_u8(vget_high_u8(bits));
  }
  for (; index < source.size(); ++index) newline_count += source[index] == '\n';
#elif defined(__AVX2__)
  const __m256i newline = _mm256_set1_epi8('\n');
  std::size_t index = 0;
  for (; index + 32 <= source.size(); index += 32) {
    const __m256i bytes = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(source.data() + index));
    const __m256i matches = _mm256_cmpeq_epi8(bytes, newline);
    newline_count += static_cast<std::size_t>(__builtin_popcount(
        static_cast<unsigned int>(_mm256_movemask_epi8(matches))));
  }
  for (; index < source.size(); ++index) newline_count += source[index] == '\n';
#else
  for (const char ch : source) newline_count += ch == '\n';
#endif
  return 1 + newline_count;
}

std::size_t count_tokens(std::string_view source) { return count_tokens_fast(source); }

std::size_t count_tokens_reference(std::string_view source) {
  std::vector<ParseError> errors;
  const std::vector<Token> tokens = lex(source, errors);
  std::size_t count = 0;
  for (const Token& token : tokens) {
    if (token.kind != TokenKind::Newline && token.kind != TokenKind::End) ++count;
  }
  return count;
}

}  // namespace parser
