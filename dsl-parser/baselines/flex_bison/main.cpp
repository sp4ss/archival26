#include <cstddef>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

extern "C" {
extern FILE* yyin;
extern int yyparse(void);
extern std::size_t flex_bison_token_count;
int yyerror(const char*) { return 0; }
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: flex_bison_baseline FILE\n";
    return 2;
  }
  std::ifstream input(argv[1]);
  if (!input) {
    std::cerr << "cannot open input: " << argv[1] << '\n';
    return 2;
  }
  const std::string source((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  FILE* temporary = std::tmpfile();
  if (!temporary) return 2;
  std::fwrite(source.data(), 1, source.size(), temporary);
  std::rewind(temporary);
  yyin = temporary;
  const int status = yyparse();
  std::fclose(temporary);
  std::cout << "{\"parser\":\"flex-bison\",\"ok\":" << (status == 0 ? "true" : "false")
            << ",\"tokens\":" << flex_bison_token_count << "}\n";
  return status == 0 ? 0 : 1;
}
