cmake_minimum_required(VERSION 3.20)
project(simt_cc LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SIMT_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" ON)

add_executable(simt_cc
  src/core.cpp
  src/backend.cpp
  src/main.cpp
)

target_include_directories(simt_cc PRIVATE include)
target_compile_options(simt_cc PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(SIMT_SANITIZERS)
  target_compile_options(simt_cc PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
  target_link_options(simt_cc PRIVATE -fsanitize=address,undefined)
endif()

enable_testing()
add_test(NAME benchmarks COMMAND simt_cc)
add_test(NAME diff_fuzz_10k COMMAND simt_cc --fuzz 10000 --seed 42)
