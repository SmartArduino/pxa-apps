// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace local_music {
enum class Codec { none, wav, mp3, aac };
inline Codec codec(std::string_view name) {
    const auto dot = name.rfind('.');
    if (dot == name.npos || name.size() - dot != 4) return Codec::none;
    char extension[3];
    for (unsigned i = 0; i < 3; ++i) {
        const char c = name[dot + 1 + i];
        extension[i] = c >= 'A' && c <= 'Z' ? char(c + ('a' - 'A')) : c;
    }
    const std::string_view ext(extension, 3);
    return ext == "wav" ? Codec::wav : ext == "mp3" ? Codec::mp3 : ext == "aac" ? Codec::aac : Codec::none;
}
inline uint32_t le(const uint8_t* data, unsigned length) {
    uint32_t value = 0;
    for (unsigned i = 0; i < length; ++i) value |= uint32_t(data[i]) << (i * 8);
    return value;
}
struct Format {
    Codec codec = Codec::none;
    uint8_t channels = 0;
    uint32_t rate = 0;
    uint64_t first = 0, end = 0, frames = 0;
    uint64_t duration_ms() const { return rate ? frames * 1000 / rate : 0; }
    uint64_t seek_offset(uint64_t ms) const {
        if (!frames) return first;
        const uint64_t frame = std::min(frames, ms * rate / 1000);
        if (codec == Codec::wav) return first + frame * channels * 2;
        return first + uint64_t(double(end - first) * double(frame) / double(frames));
    }
};
inline bool wave_format(const uint8_t* data, Format& out) {
    const auto channels = le(data + 2, 2);
    const auto rate = le(data + 4, 4);
    if (le(data, 2) != 1 || le(data + 14, 2) != 16 || channels < 1 || channels > 2 ||
        rate < 8000 || rate > 48000 || le(data + 12, 2) != channels * 2 ||
        le(data + 8, 4) != rate * channels * 2) return false;
    out.channels = uint8_t(channels);
    out.rate = rate;
    return true;
}
inline uint32_t id3_bytes(const uint8_t* header) {
    if (std::string_view(reinterpret_cast<const char*>(header), 3) != "ID3") return 0;
    if ((header[6] | header[7] | header[8] | header[9]) & 128) return UINT32_MAX;
    const uint32_t bytes = (uint32_t(header[6]) << 21) | (uint32_t(header[7]) << 14) |
        (uint32_t(header[8]) << 7) | header[9];
    return bytes + 10 + (header[3] == 4 && (header[5] & 16) ? 10 : 0);
}
struct Adts {
    uint32_t rate = 0;
    uint8_t channels = 0;
    uint16_t bytes = 0;
};
inline Adts adts_header(const uint8_t* p, size_t count) {
    constexpr uint32_t rates[] = {96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350};
    if (count < 7 || p[0] != 0xff || (p[1] & 0xf6) != 0xf0 || p[2] >> 6 != 1 || (p[6] & 3))
        return {};
    const unsigned frequency = (p[2] >> 2) & 15;
    const unsigned channels = ((p[2]&1)<<2) | (p[3]>>6);
    const unsigned length = ((p[3]&3)<<11) | (p[4]<<3) | (p[5]>>5);
    if (frequency < 3 || frequency > 11 || channels < 1 || channels > 2 ||
        length <= unsigned(p[1]&1 ? 7 : 9)) return {};
    return {rates[frequency], uint8_t(channels), uint16_t(length)};
}
inline uint64_t mp3_xing_frames(const uint8_t* data, size_t size, int samples_per_frame) {
    if (size < 4) return 0;
    const bool mpeg1 = (data[1] & 0x18) == 0x18;
    const bool mono = (data[3] & 0xc0) == 0xc0;
    const size_t at = 4 + (mpeg1 ? (mono ? 17 : 32) : (mono ? 9 : 17)) + (!(data[1] & 1) ? 2 : 0);
    if (size < at + 12 || !(data[at + 7] & 1)) return 0;
    const std::string_view tag(reinterpret_cast<const char*>(data + at), 4);
    if (tag != "Xing" && tag != "Info") return 0;
    uint64_t count = 0;
    for (unsigned i = 0; i < 4; ++i) count = (count << 8) | data[at + 8 + i];
    return count * unsigned(samples_per_frame);
}
} // namespace local_music
