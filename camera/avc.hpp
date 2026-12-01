// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace camera_media {
struct AvcConfig {
    std::array<std::byte, 96> data{};
    uint8_t size = 0;
};

struct AnnexNal {
    size_t start, payload, end;
};

inline size_t start_code(std::span<const std::byte> bytes, size_t at) {
    for (; at + 3 <= bytes.size(); ++at) {
        if (bytes[at] == std::byte{} && bytes[at+1] == std::byte{} &&
            (bytes[at+2] == std::byte{1} ||
             (at + 4 <= bytes.size() && bytes[at+2] == std::byte{} && bytes[at+3] == std::byte{1})))
            return at;
    }
    return bytes.size();
}

// Encoders normally emit four-byte start codes. Rewrite them in place and
// move payload bytes only when a three-byte start code needs expansion.
inline size_t avc_sample(std::span<std::byte> buffer, size_t bytes, AvcConfig& config, bool& key) {
    if (!bytes || bytes > buffer.size()) return 0;
    const auto input = buffer.first(bytes);
    std::array<AnnexNal, 32> units{};
    size_t count = 0, result = 0;
    key = false;
    std::span<const std::byte> sps, pps;
    for (size_t start = start_code(input, 0); start < bytes;) {
        if (count == units.size()) return 0;
        const size_t payload = start + (input[start+2] == std::byte{1} ? 3 : 4);
        const auto next = start_code(input, payload);
        if (payload == next) return 0;
        units[count++] = {start, payload, next};
        const auto nal = input.subspan(payload, next - payload);
        result += 4 + nal.size();
        switch (std::to_integer<unsigned>(nal.front()) & 31) {
            case 5: key = true; break;
            case 7: sps = nal; break;
            case 8: pps = nal; break;
        }
        start = next;
    }
    if (!count || units[0].start || result > buffer.size()) return 0;
    if (!config.size) {
        if (!key || sps.size() < 4 || pps.empty() || 11 + sps.size() + pps.size() > config.data.size())
            return 0;
        auto* out = config.data.data();
        out[0] = std::byte{1};
        std::copy_n(sps.begin()+1, 3, out+1);
        out[4] = std::byte{0xff}; out[5] = std::byte{0xe1};
        out[6] = std::byte{}; out[7] = std::byte(sps.size());
        std::copy(sps.begin(), sps.end(), out+8);
        out += 8 + sps.size();
        *out++ = std::byte{1}; *out++ = std::byte{}; *out++ = std::byte(pps.size());
        std::copy(pps.begin(), pps.end(), out);
        config.size = uint8_t(11 + sps.size() + pps.size());
    }
    auto end = result;
    while (count) {
        const auto& unit = units[--count];
        const auto length = unit.end - unit.payload;
        end -= length;
        if (end != unit.payload) std::memmove(buffer.data()+end, buffer.data()+unit.payload, length);
        end -= 4;
        for (unsigned i = 0; i < 4; ++i) buffer[end+i] = std::byte(length >> (24 - 8*i));
    }
    return result;
}

inline bool annex_sample(std::span<std::byte> data) {
    if (data.empty()) return false;
    for (size_t at = 0; at < data.size();) {
        if (data.size() - at < 4) return false;
        uint32_t bytes = 0;
        for (unsigned i = 0; i < 4; ++i) bytes = bytes << 8 | std::to_integer<unsigned>(data[at+i]);
        if (!bytes || bytes > data.size() - at - 4) return false;
        data[at] = data[at+1] = data[at+2] = std::byte{};
        data[at+3] = std::byte{1};
        at += 4 + bytes;
    }
    return true;
}
} // namespace camera_media
