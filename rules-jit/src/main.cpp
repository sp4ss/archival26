#include "rules.hpp"

#include <fstream>
#include <iostream>
#include <iterator>

int main(int argc, char** argv) {
  if (argc != 2 && argc != 3) {
    std::cerr << "usage: rules_cli RULES_FILE [--emit-mlir]\n";
    return 2;
  }
  std::ifstream input(argv[1]);
  const std::string source((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  const rules::Schema schema{{{"amount", rules::ValueType::Number},
                              {"country", rules::ValueType::String},
                              {"risk.score", rules::ValueType::Number},
                              {"merchant.category", rules::ValueType::String},
                              {"customer.id", rules::ValueType::String}}};
  const rules::CompileResult result = rules::compile(source, schema);
  for (const auto& error : result.diagnostics)
    std::cerr << error.line << ':' << error.column << ": " << error.message << '\n';
  if (!result.ok()) return 1;
  if (argc == 3) {
    if (std::string(argv[2]) != "--emit-mlir") {
      std::cerr << "unknown option: " << argv[2] << '\n';
      return 2;
    }
    std::cout << rules::emit_mlir(result.program, schema);
    return 0;
  }
  std::cout << "compiled " << result.program.rules.size() << " rules\n";
}
