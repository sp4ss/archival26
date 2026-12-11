%{
#include <stddef.h>

int yylex(void);
int yyerror(const char* message);
%}

%token IDENT NUMBER STRING BOOL AND OR NOT IN CMP
%start file

%%

file:
    lines
;

lines:
    /* empty */
  | lines line
;

line:
    '\n'
  | statement terminator
  | statement
;

terminator:
    ';' '\n'
  | ';'
  | '\n'
;

statement:
    IDENT optional_expression
;

optional_expression:
    /* empty */
  | expression
;

expression:
    disjunction
;

disjunction:
    conjunction
  | disjunction OR conjunction
;

conjunction:
    unary
  | conjunction AND unary
;

unary:
    NOT comparison
  | comparison
;

comparison:
    primary
  | primary CMP primary
  | primary IN primary
;

primary:
    IDENT
  | NUMBER
  | STRING
  | BOOL
  | '[' list ']'
  | '(' expression ')'
;

list:
    /* empty */
  | primary
  | list ',' primary
;
