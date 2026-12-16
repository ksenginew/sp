#pragma once

#include <cstdint>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace kv {

class Kv {
public:
    explicit Kv(std::size_t initial_bucket_count = 16) {
        map_.reserve(initial_bucket_count);
    }

    // Returns true if a new key was inserted, false if an existing key was updated.
    bool put(const std::string& key, const std::string& value) {
        auto [it, inserted] = map_.insert_or_assign(key, value);
        return inserted;
    }

    bool put(std::string&& key, std::string&& value) {
        auto [it, inserted] = map_.insert_or_assign(std::move(key), std::move(value));
        return inserted;
    }

    std::optional<std::string> get(const std::string& key) const {
        auto it = map_.find(key);
        if (it == map_.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    bool contains(const std::string& key) const {
        return map_.find(key) != map_.end();
    }

    bool erase(const std::string& key) {
        return map_.erase(key) > 0;
    }

    void clear() noexcept {
        map_.clear();
    }

    std::size_t size() const noexcept {
        return map_.size();
    }

    bool empty() const noexcept {
        return map_.empty();
    }

    std::size_t bucket_count() const noexcept {
        return map_.bucket_count();
    }

    // Binary persistence using length-prefixed strings
    void save(const std::string& path) const {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw std::runtime_error("Failed to open file for writing: " + path);
        }

        write_u64(out, static_cast<std::uint64_t>(map_.size()));
        for (const auto& [k, v] : map_) {
            write_str(out, k);
            write_str(out, v);
        }
        if (!out) {
            throw std::runtime_error("Write error while saving database: " + path);
        }
    }

    void load(const std::string& path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            throw std::runtime_error("Failed to open file for reading: " + path);
        }

        std::uint64_t count = read_u64(in);
        std::unordered_map<std::string, std::string> fresh;
        fresh.reserve(static_cast<std::size_t>(count));

        for (std::uint64_t i = 0; i < count; ++i) {
            std::string k = read_str(in);
            std::string v = read_str(in);
            if (!in) {
                throw std::runtime_error("Unexpected EOF or read error while loading database: " + path);
            }
            fresh.insert_or_assign(std::move(k), std::move(v));
        }

        map_ = std::move(fresh);
    }

private:
    std::unordered_map<std::string, std::string> map_;

    static void write_u64(std::ostream& out, std::uint64_t val) {
        out.write(reinterpret_cast<const char*>(&val), sizeof(val));
    }

    static std::uint64_t read_u64(std::istream& in) {
        std::uint64_t val = 0;
        in.read(reinterpret_cast<char*>(&val), sizeof(val));
        return val;
    }

    static void write_str(std::ostream& out, const std::string& s) {
        write_u64(out, static_cast<std::uint64_t>(s.size()));
        if (!s.empty()) {
            out.write(s.data(), static_cast<std::streamsize>(s.size()));
        }
    }

    static std::string read_str(std::istream& in) {
        std::uint64_t len = read_u64(in);
        std::string s(static_cast<std::size_t>(len), '\0');
        if (len > 0) {
            in.read(s.data(), static_cast<std::streamsize>(len));
        }
        return s;
    }
};

} // namespace kv