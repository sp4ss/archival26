%option noyywrap nounput noinput

%{
#include "flex_bison.tab.h"
#include <stddef.h>

size_t flex_bison_token_count = 0;
#define TOKEN(value) do { ++flex_bison_token_count; return (value); } while (0)
%}

%%

[ \t\r]+                         ;
\n                               return '\n';
"and"                            TOKEN(AND);
"or"                             TOKEN(OR);
"not"                            TOKEN(NOT);
"in"                             TOKEN(IN);
"true"|"false"                   TOKEN(BOOL);
\"([^\"\\]|\\.)*\"              TOKEN(STRING);
-?[0-9]+(\.[0-9]+)?              TOKEN(NUMBER);
[a-zA-Z_][a-zA-Z0-9_.]*           TOKEN(IDENT);
"!="|"<="|">="|"="|"<"|">"      TOKEN(CMP);
.                                 TOKEN(yytext[0]);
