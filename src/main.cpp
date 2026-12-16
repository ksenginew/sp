#include "kv.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

// Prevents the compiler from eliminating results in release builds.
volatile std::size_t g_sink = 0;

template <typename Fn>
double measure_seconds(Fn&& fn) {
    auto start = Clock::now();
    fn();
    auto end = Clock::now();
    return std::chrono::duration<double>(end - start).count();
}

void print_metric(const char* name, std::size_t ops, double elapsed_sec) {
    double ops_per_sec = static_cast<double>(ops) / elapsed_sec;
    double ns_per_op = (elapsed_sec * 1e9) / static_cast<double>(ops);
    std::cout << std::left << std::setw(22) << name
              << std::right << std::setw(12) << ops << " ops | "
              << std::fixed << std::setprecision(4) << std::setw(8) << elapsed_sec << " s | "
              << std::setprecision(0) << std::setw(12) << ops_per_sec << " ops/s | "
              << std::setprecision(1) << std::setw(8) << ns_per_op << " ns/op\n";
}

std::vector<std::string> make_keys(std::size_t count, const char* prefix) {
    std::vector<std::string> keys;
    keys.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        keys.push_back(std::string(prefix) + "_" + std::to_string(i));
    }
    return keys;
}

std::vector<std::string> make_values(std::size_t count, std::size_t val_bytes) {
    std::string base(val_bytes, 'x');
    std::vector<std::string> vals;
    vals.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::string v = base;
        std::string tag = std::to_string(i);
        for (std::size_t j = 0; j < tag.size() && j < v.size(); ++j) {
            v[j] = tag[j];
        }
        vals.push_back(std::move(v));
    }
    return vals;
}

} // namespace

int main(int argc, char* argv[]) {
    std::size_t num_items = (argc > 1) ? std::strtoull(argv[1], nullptr, 10) : 200000;
    std::size_t val_bytes = (argc > 2) ? std::strtoull(argv[2], nullptr, 10) : 64;
    const std::string db_path = "bench_kv.bin";

    std::cout << "Benchmarking kv: items=" << num_items
              << ", value_size=" << val_bytes << " bytes\n"
              << std::string(78, '-') << "\n";

    auto keys = make_keys(num_items, "key");
    auto missing_keys = make_keys(num_items, "missing");
    auto values = make_values(num_items, val_bytes);
    auto updated_values = make_values(num_items, val_bytes);
    for (auto& v : updated_values) {
        if (!v.empty()) v.back() = 'y';
    }

    // Shuffled access order to avoid sequential cache bias during reads/erases
    std::vector<std::size_t> order(num_items);
    for (std::size_t i = 0; i < num_items; ++i) order[i] = i;
    std::mt19937_64 rng(42);
    std::shuffle(order.begin(), order.end(), rng);

    kv::Kv db(num_items * 2);

    // 1. Insert (put new keys)
    double t_insert = measure_seconds([&]() {
        for (std::size_t i = 0; i < num_items; ++i) {
            db.put(keys[i], values[i]);
        }
    });
    print_metric("put (insert)", num_items, t_insert);

    // 2. Overwrite (put existing keys)
    double t_overwrite = measure_seconds([&]() {
        for (std::size_t idx : order) {
            db.put(keys[idx], updated_values[idx]);
        }
    });
    print_metric("put (overwrite)", num_items, t_overwrite);

    // 3. Get (hits)
    std::size_t hits = 0;
    double t_get_hit = measure_seconds([&]() {
        for (std::size_t idx : order) {
            if (auto v = db.get(keys[idx])) {
                hits += v->size();
            }
        }
    });
    g_sink = g_sink + hits;
    print_metric("get (hit)", num_items, t_get_hit);

    // 4. Get (misses)
    std::size_t misses = 0;
    double t_get_miss = measure_seconds([&]() {
        for (std::size_t idx : order) {
            if (!db.get(missing_keys[idx]).has_value()) {
                ++misses;
            }
        }
    });
    g_sink = g_sink + misses;
    print_metric("get (miss)", num_items, t_get_miss);

    // 5. Contains
    std::size_t found = 0;
    double t_contains = measure_seconds([&]() {
        for (std::size_t idx : order) {
            if (db.contains(keys[idx])) {
                ++found;
            }
        }
    });
    g_sink = g_sink + found;
    print_metric("contains (hit)", num_items, t_contains);

    // 6. Save to disk
    double t_save = measure_seconds([&]() {
        db.save(db_path);
    });
    auto file_bytes = fs::exists(db_path) ? fs::file_size(db_path) : 0;
    std::cout << std::left << std::setw(22) << "save (snapshot)"
              << std::right << std::setw(12) << num_items << " ops | "
              << std::fixed << std::setprecision(4) << std::setw(8) << t_save << " s | "
              << std::setprecision(2) << std::setw(9)
              << (static_cast<double>(file_bytes) / (1024.0 * 1024.0)) / t_save << " MB/s\n";

    // 7. Load from disk
    kv::Kv loaded;
    double t_load = measure_seconds([&]() {
        loaded.load(db_path);
    });
    g_sink = g_sink + loaded.size();
    std::cout << std::left << std::setw(22) << "load (snapshot)"
              << std::right << std::setw(12) << loaded.size() << " ops | "
              << std::fixed << std::setprecision(4) << std::setw(8) << t_load << " s | "
              << std::setprecision(2) << std::setw(9)
              << (static_cast<double>(file_bytes) / (1024.0 * 1024.0)) / t_load << " MB/s\n";

    // 8. Erase
    double t_erase = measure_seconds([&]() {
        for (std::size_t idx : order) {
            db.erase(keys[idx]);
        }
    });
    print_metric("erase", num_items, t_erase);

    std::error_code ec;
    fs::remove(db_path, ec);

    return 0;
}