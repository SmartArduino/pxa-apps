// SPDX-License-Identifier: MIT
#pragma once
#include <pxa/app.hpp>
#include <map>

namespace files {
struct ZipEntry {
    uint32_t packed = 0, size = 0, crc = 0, offset = 0;
    uint16_t method = 0, flags = 0, day = 0, time = 0;
    bool directory = false, implicit = false;
};
struct Archive {
    pxa::File source;
    std::map<std::string, ZipEntry, std::less<>> entries;
    uint32_t data_end = 0;
    std::string name, inside;
};
pxa::Task<Archive> open_zip(pxa::Context &, pxa::File, uint64_t);
pxa::Task<void> unzip(pxa::Context &, Archive &, const std::string &, uint64_t output, const bool &cancelled);
bool valid_zip_path(std::string_view);
bool inflate_block(std::span<const std::byte>, std::span<std::byte>);
} // namespace files
