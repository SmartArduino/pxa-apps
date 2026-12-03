// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace media {
enum class RepeatMode : uint8_t { off, one, folder };

constexpr RepeatMode next_repeat_mode(RepeatMode mode, bool has_folder) {
    if (mode == RepeatMode::off) return RepeatMode::one;
    if (mode == RepeatMode::one && has_folder) return RepeatMode::folder;
    return RepeatMode::off;
}

// Keep the directory cursor after each match and remember the first file for
// wraparound. Only callers' playable entries are passed to consider().
struct RepeatDirectory {
    std::string first_name;
    uint64_t first_size = 0;
    bool found_current = false;

    bool consider(std::string_view name, uint64_t size, std::string_view current) {
        if (first_name.empty()) {
            first_name.assign(name);
            first_size = size;
        }
        if (found_current) return true;
        found_current = name == current;
        return false;
    }
};
} // namespace media
