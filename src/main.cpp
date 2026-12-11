#include "parser.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: parser_cli FILE\n";
    return 2;
  }
  std::ifstream input(argv[1]);
  if (!input) {
    std::cerr << "cannot open input: " << argv[1] << '\n';
    return 2;
  }
  const std::string source((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  const parser::ParseResult result = parser::parse(source);
  if (!result.ok()) {
    for (const parser::ParseError& error : result.errors) {
      std::cerr << error.line << ':' << error.column << ": " << error.message << '\n';
    }
    return 1;
  }
  std::cout << parser::print(result);
  return 0;
}
