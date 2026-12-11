cmake_minimum_required(VERSION 3.23)
project(project_3_lsm LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ENABLE_SANITIZERS "Build with address and undefined-behavior sanitizers" OFF)
if(ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

add_library(lsm_core src/lsm.cpp)
target_include_directories(lsm_core PUBLIC include)
target_compile_options(lsm_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(lsm_sim src/main.cpp)
target_link_libraries(lsm_sim PRIVATE lsm_core)

add_executable(lsm_tests tests/lsm_tests.cpp)
target_link_libraries(lsm_tests PRIVATE lsm_core)

enable_testing()
add_test(NAME lsm_tests COMMAND lsm_tests)
