// SPDX-License-Identifier: MIT
#pragma once
#include <pxa/app.hpp>
#include <vector>

namespace files {
using Bytes = std::vector<std::byte>;
struct Package {
  std::string title, version, id, description, min_sdk, target_sdk;
  uint64_t sequence = 0, unpacked = 0;
  std::vector<std::string> targets, permissions;
  Bytes icon;
  unsigned files = 0;
};
struct PackageOutput {
  pxa::Context &ctx;
  const bool &cancelled;
  std::string directory;
};
pxa::Task<Package> read_package(pxa::File &file, uint64_t size,
                                bool details = false,
                                PackageOutput *output = nullptr);
pxa::Task<std::string> image_info(pxa::File &file, uint64_t size);
pxa::Result<void> read_exact(pxa::File &file, std::span<std::byte> out);
pxa::Result<void> write_all(pxa::File &file, std::span<const std::byte> bytes);
} // namespace files
