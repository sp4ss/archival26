cmake_minimum_required(VERSION 3.23)
project(project_1_parser VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

add_library(parser_core src/parser.cpp)
target_include_directories(parser_core PUBLIC include)
target_compile_options(parser_core PRIVATE -Wall -Wextra -Wpedantic)

if(ENABLE_SANITIZERS)
  target_compile_options(parser_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_link_options(parser_core PUBLIC -fsanitize=address,undefined)
endif()

add_executable(parser_cli src/main.cpp)
target_link_libraries(parser_cli PRIVATE parser_core)

add_executable(parser_tests tests/parser_tests.cpp)
target_link_libraries(parser_tests PRIVATE parser_core)

add_executable(parser_bench bench/parser_bench.cpp)
target_link_libraries(parser_bench PRIVATE parser_core)

find_program(BISON_EXECUTABLE bison)
find_program(FLEX_EXECUTABLE flex)
if(BISON_EXECUTABLE AND FLEX_EXECUTABLE)
  set(FLEX_BISON_DIR ${CMAKE_CURRENT_BINARY_DIR}/flex_bison)
  set(FLEX_BISON_PARSER ${FLEX_BISON_DIR}/flex_bison.tab.c)
  set(FLEX_BISON_HEADER ${FLEX_BISON_DIR}/flex_bison.tab.h)
  set(FLEX_BISON_SCANNER ${FLEX_BISON_DIR}/lex.yy.c)
  add_custom_command(
    OUTPUT ${FLEX_BISON_PARSER} ${FLEX_BISON_HEADER} ${FLEX_BISON_SCANNER}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${FLEX_BISON_DIR}
    COMMAND ${BISON_EXECUTABLE} -d -o ${FLEX_BISON_PARSER}
            ${CMAKE_CURRENT_SOURCE_DIR}/baselines/flex_bison/flex_bison.y
    COMMAND ${FLEX_EXECUTABLE} -o ${FLEX_BISON_SCANNER}
            ${CMAKE_CURRENT_SOURCE_DIR}/baselines/flex_bison/flex_bison.l
    DEPENDS baselines/flex_bison/flex_bison.y baselines/flex_bison/flex_bison.l
    VERBATIM)
  add_executable(flex_bison_baseline
    baselines/flex_bison/main.cpp ${FLEX_BISON_PARSER} ${FLEX_BISON_SCANNER})
  target_include_directories(flex_bison_baseline PRIVATE ${FLEX_BISON_DIR})
  target_compile_options(flex_bison_baseline PRIVATE -w)
  add_test(NAME flex_bison_t0_valid
           COMMAND flex_bison_baseline ${CMAKE_CURRENT_SOURCE_DIR}/testdata/t0_valid.dsl)
  add_test(NAME flex_bison_t0_invalid
           COMMAND flex_bison_baseline ${CMAKE_CURRENT_SOURCE_DIR}/testdata/t0_invalid.dsl)
  set_tests_properties(flex_bison_t0_invalid PROPERTIES WILL_FAIL TRUE)
endif()

enable_testing()
add_test(NAME parser_tests COMMAND parser_tests)
