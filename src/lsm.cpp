#include "lsm.hpp"

#include <algorithm>
#include <mutex>
#include <random>

namespace lsm {

Store::Store(std::size_t memtable_limit) : memtable_limit_(std::max<std::size_t>(1, memtable_limit)) {}

void Store::put(std::string key, std::string value) {
    std::unique_lock lock(mutex_);
    memtable_[std::move(key)] = std::move(value);
    ++stats_.puts;
    maybe_flush();
}

void Store::erase(std::string key) {
    std::unique_lock lock(mutex_);
    memtable_[std::move(key)] = std::nullopt;
    ++stats_.deletes;
    maybe_flush();
}

std::optional<std::optional<std::string>> Store::lookup(std::string_view key) const {
    auto in_table = [key](const Table& table) -> std::optional<std::optional<std::string>> {
        auto it = table.find(std::string(key));
        if (it == table.end()) return std::nullopt;
        return it->second;
    };
    if (auto result = in_table(memtable_)) return result;
    for (const auto& run : runs_) {
        if (auto result = in_table(run)) return result;
    }
    return std::nullopt;
}

std::optional<std::string> Store::get(std::string_view key) const {
    std::shared_lock lock(mutex_);
    auto result = lookup(key);
    if (!result || !*result) return std::nullopt;
    return **result;
}

std::vector<Entry> Store::scan() const {
    std::shared_lock lock(mutex_);
    std::map<std::string, std::optional<std::string>> visible;
    auto absorb = [&visible](const Table& table) {
        for (const auto& [key, value] : table) visible.emplace(key, value);
    };
    absorb(memtable_);
    for (const auto& run : runs_) absorb(run);

    std::vector<Entry> result;
    for (const auto& [key, value] : visible) {
        if (value) result.push_back({key, value});
    }
    return result;
}

void Store::flush() {
    std::unique_lock lock(mutex_);
    if (memtable_.empty()) return;
    runs_.insert(runs_.begin(), std::move(memtable_));
    memtable_.clear();
    ++stats_.flushes;
    stats_.immutable_runs = runs_.size();
}

void Store::compact() {
    std::unique_lock lock(mutex_);
    if (runs_.size() < 2) return;
    Table merged;
    for (const auto& run : runs_) {
        for (const auto& [key, value] : run) merged.emplace(key, value);
    }
    runs_.clear();
    runs_.push_back(std::move(merged));
    ++stats_.compactions;
    stats_.immutable_runs = runs_.size();
}

std::size_t Store::pending_entries() const noexcept {
    std::shared_lock lock(mutex_);
    return memtable_.size();
}
std::size_t Store::run_count() const noexcept {
    std::shared_lock lock(mutex_);
    return runs_.size();
}
Stats Store::stats() const noexcept {
    std::shared_lock lock(mutex_);
    return stats_;
}

void Store::maybe_flush() {
    // Called by put/erase while mutex_ is held; keep maintenance inline to
    // avoid recursively acquiring the non-recursive writer lock.
    if (memtable_.size() >= memtable_limit_) {
        runs_.insert(runs_.begin(), std::move(memtable_));
        memtable_.clear();
        ++stats_.flushes;
        stats_.immutable_runs = runs_.size();
    }
    if (runs_.size() >= 4) {
        Table merged;
        for (const auto& run : runs_)
            for (const auto& [key, value] : run) merged.emplace(key, value);
        runs_.clear();
        runs_.push_back(std::move(merged));
        ++stats_.compactions;
        stats_.immutable_runs = runs_.size();
    }
}

SimulationResult simulate(std::uint64_t seed, std::size_t operations,
                          std::size_t key_count, std::size_t memtable_limit) {
    Store store(memtable_limit);
    std::map<std::string, std::string> model;
    std::mt19937_64 rng(seed);
    std::uniform_int_distribution<std::size_t> key_dist(0, key_count ? key_count - 1 : 0);
    std::uniform_int_distribution<int> op_dist(0, 9);
    for (std::size_t i = 0; i < operations; ++i) {
        std::string key = "k" + std::to_string(key_dist(rng));
        if (op_dist(rng) < 7) {
            std::string value = "v" + std::to_string(rng());
            store.put(key, value);
            model[key] = std::move(value);
        } else {
            store.erase(key);
            model.erase(key);
        }
        if (i % 31 == 0 && store.run_count() > 1) store.compact();
    }
    store.flush();
    store.compact();
    const auto actual = store.scan();
    bool match = actual.size() == model.size();
    if (match) {
        for (const auto& [key, value] : model) {
            auto got = store.get(key);
            if (!got || *got != value) { match = false; break; }
        }
    }
    const auto s = store.stats();
    return {seed, operations, s.flushes, s.compactions, match};
}

} // namespace lsm
