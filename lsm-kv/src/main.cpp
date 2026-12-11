#include "lsm.hpp"

#include <cstdlib>
#include <iostream>

int main(int argc, char** argv) {
    const auto operations = argc > 1 ? std::stoull(argv[1]) : 10000;
    const auto seed = argc > 2 ? std::stoull(argv[2]) : 2135587861ULL;
    const auto result = lsm::simulate(seed, operations, 1000, 64);
    std::cout << "seed=" << result.seed << " operations=" << result.operations
              << " flushes=" << result.flushes << " compactions=" << result.compactions
              << " model_match=" << (result.model_match ? "true" : "false") << '\n';
    return result.model_match ? EXIT_SUCCESS : EXIT_FAILURE;
}
