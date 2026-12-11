#include "lsm.hpp"

#include <cassert>
#include <thread>

int main() {
    lsm::Store store(2);
    store.put("b", "2");
    store.put("a", "1");
    assert(store.run_count() == 1);

    lsm::Store concurrent(32);
    auto writer = [&concurrent](int base) {
        for (int i = 0; i < 100; ++i)
            concurrent.put("thread-" + std::to_string(base + i), "value");
    };
    std::thread first(writer, 0);
    std::thread second(writer, 100);
    first.join();
    second.join();
    assert(concurrent.scan().size() == 200);
    assert(store.get("a") == "1");
    store.put("a", "new");
    assert(store.get("a") == "new");
    store.erase("a");
    assert(!store.get("a"));
    store.put("c", "3");
    store.flush();
    auto rows = store.scan();
    assert(rows.size() == 2 && rows[0].key == "b" && rows[1].key == "c");
    store.put("b", "newer");
    store.flush();
    assert(store.get("b") == "newer");
    store.compact();
    assert(store.run_count() == 1);

    auto result = lsm::simulate(2135587861ULL, 5000, 100, 8);
    assert(result.model_match);
    assert(result.flushes > 0);
    return 0;
}
