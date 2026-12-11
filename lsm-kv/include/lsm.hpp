#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <shared_mutex>
#include <vector>

namespace lsm {

struct Entry {
    std::string key;
    std::optional<std::string> value;
};

struct Stats {
    std::size_t puts = 0;
    std::size_t deletes = 0;
    std::size_t flushes = 0;
    std::size_t compactions = 0;
    std::size_t immutable_runs = 0;
};

class Store {
public:
    explicit Store(std::size_t memtable_limit = 64);

    void put(std::string key, std::string value);
    void erase(std::string key);
    [[nodiscard]] std::optional<std::string> get(std::string_view key) const;
    [[nodiscard]] std::vector<Entry> scan() const;

    // Publish the mutable memtable as an immutable sorted run.
    void flush();
    // Merge all immutable runs, retaining only the newest visible version.
    void compact();

    [[nodiscard]] std::size_t pending_entries() const noexcept;
    [[nodiscard]] std::size_t run_count() const noexcept;
    [[nodiscard]] Stats stats() const noexcept;

private:
    using Table = std::map<std::string, std::optional<std::string>>;

    std::size_t memtable_limit_;
    Table memtable_;
    std::vector<Table> runs_; // newest first
    Stats stats_;
    mutable std::shared_mutex mutex_;

    void maybe_flush();
    [[nodiscard]] std::optional<std::optional<std::string>> lookup(std::string_view key) const;
};

struct SimulationResult {
    std::uint64_t seed = 0;
    std::size_t operations = 0;
    std::size_t flushes = 0;
    std::size_t compactions = 0;
    bool model_match = false;
};

SimulationResult simulate(std::uint64_t seed, std::size_t operations,
                          std::size_t key_count, std::size_t memtable_limit);

} // namespace lsm
