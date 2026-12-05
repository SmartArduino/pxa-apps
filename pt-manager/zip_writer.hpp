// SPDX-License-Identifier: MIT
#pragma once
#include "preview.hpp"
namespace files {
struct ZipWriter {
    pxa::File output;
    Bytes index;
    uint32_t position = 0, path_bytes = 0, count = 0;
    uint16_t day = 0x21, time = 0;
    pxa::Result<void> write(std::span<const std::byte>);
    pxa::Task<void> append(pxa::Context &, const std::string &path, pxa::File *input, uint64_t size,
                           const bool &cancelled);
    pxa::Result<void> finish();
};
} // namespace files
