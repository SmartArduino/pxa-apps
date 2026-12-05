// SPDX-License-Identifier: MIT
#include "preview.hpp"
#include "../browser/vendor/zlib/zlib.h"
#include "archive.hpp"
#include "vendor/picosha2/picosha2.h"
#include <set>

namespace files {
using namespace pxa;
using wire::get16;
using wire::get32;
using wire::get64;
constexpr auto malformed = std::unexpected(Error::protocol_error);

Result<void> read_exact(File &file, std::span<std::byte> out) {
  while (!out.empty()) {
    auto n = file.read(out.first(std::min<size_t>(4096, out.size())));
    if (!n)
      return std::unexpected(n.error());
    if (!*n)
      return malformed;
    out = out.subspan(*n);
  }
  return {};
}
Result<void> write_all(File &file, std::span<const std::byte> data) {
  while (!data.empty()) {
    auto n = file.write(data.first(std::min<size_t>(4096, data.size())));
    if (!n)
      return std::unexpected(n.error());
    if (!*n)
      return std::unexpected(Error::io_error);
    data = data.subspan(*n);
  }
  return {};
}
static std::string string_of(std::span<const std::byte> b) {
  return {reinterpret_cast<const char *>(b.data()), b.size()};
}
template <class Visitor>
bool records(std::span<const std::byte> data, Visitor visit) {
  while (!data.empty()) {
    if (data.size() < 4)
      return false;
    auto tag = get16(data.data()) & 0x7fff;
    auto n = get16(data.data() + 2);
    if (n > data.size() - 4 || !visit(tag, data.subspan(4, n)))
      return false;
    data = data.subspan(4 + n);
  }
  return true;
}
// PXA legacy containers use independent raw LZ4 blocks.
static bool lz4(std::span<const std::byte> in, std::span<std::byte> out) {
  size_t i = 0, j = 0;
  auto length = [&](unsigned n, size_t &value) {
    value = n;
    if (n == 15) {
      unsigned b;
      do {
        if (i == in.size())
          return false;
        b = std::to_integer<unsigned>(in[i++]);
        value += b;
      } while (b == 255);
    }
    return true;
  };
  while (i < in.size()) {
    unsigned token = std::to_integer<unsigned>(in[i++]);
    size_t n;
    if (!length(token >> 4, n) || n > in.size() - i || n > out.size() - j)
      return false;
    std::copy_n(in.data() + i, n, out.data() + j);
    i += n;
    j += n;
    if (i == in.size())
      return j == out.size();
    if (in.size() - i < 2)
      return false;
    size_t back = get16(in.data() + i);
    i += 2;
    if (!back || back > j || !length(token & 15, n) || n + 4 > out.size() - j)
      return false;
    for (size_t k = 0; k < n + 4; ++k, ++j)
      out[j] = out[j - back];
  }
  return false;
}
struct PackageEntry {
  std::string path;
  uint64_t size;
  std::array<unsigned char, 32> digest{};
};
Task<void> write_metadata(PackageOutput &output, const char *name,
                          std::span<const std::byte> bytes) {
  auto f = co_await output.ctx.fs().open(output.directory + "/" + name,
                                         OpenMode::write | OpenMode::create |
                                             OpenMode::exclusive);
  if (!f)
    co_return std::unexpected(f.error());
  if (auto r = write_all(*f, bytes); !r)
    co_return r;
  co_return f->close();
}
Task<Package> read_package(File &file, uint64_t size, bool details,
                           PackageOutput *output) {
  std::array<std::byte, 64> h;
  if (!read_exact(file, h) || memcmp(h.data(), "PXAC", 4) || get16(&h[4]) ||
      (get16(&h[6]) != 1 && get16(&h[6]) != 2) || get16(&h[8]) != 64 ||
      get16(&h[10]) || get64(&h[48]) != size ||
      get32(&h[60]) != crc32(0, reinterpret_cast<const Bytef *>(h.data()), 60))
    co_return malformed;
  unsigned codec = get16(&h[12]), log = get16(&h[14]),
           manifest_size = get32(&h[16]);
  unsigned count = get32(&h[28]);
  uint64_t pos =
      64ull + manifest_size + get32(&h[20]) + get32(&h[24]) + get32(&h[56]);
  if (codec > 2 || (log != 12 && log != 14 && log != 15) ||
      manifest_size < 12 || manifest_size > 65536 || count > 1024 ||
      pos > size || size - pos != get64(&h[32]))
    co_return malformed;
  Bytes manifest(manifest_size);
  if (!read_exact(file, manifest) || memcmp(manifest.data(), "PXAM", 4) ||
      get32(manifest.data() + 8) != manifest_size - 12)
    co_return malformed;
  Package result;
  result.unpacked = get64(&h[40]);
  std::string icon;
  unsigned index = UINT32_MAX;
  uint64_t icon_size = 0, declared_bytes = 0;
  std::vector<PackageEntry> entries;
  if (!records(std::span(manifest).subspan(12),
               [&](unsigned tag, auto b) {
                 if (tag >= 2 && tag <= 6 && tag != 5) {
                   if (b.size() > 1024 || !wire::valid_utf8(b))
                     return false;
                   if (tag == 2)
                     result.id = string_of(b);
                   if (tag == 3)
                     result.version = string_of(b);
                   if (tag == 4)
                     result.title = string_of(b);
                   if (tag == 6)
                     icon = string_of(b);
                 }
                 if (details && tag == 5) {
                   if (!wire::valid_utf8(b))
                     return false;
                   result.description = string_of(b);
                 }
                 if (details && (tag == 7 || tag == 8)) {
                   if (b.size() != 4)
                     return false;
                   (tag == 7 ? result.min_sdk : result.target_sdk) =
                       std::to_string(get16(b.data())) + "." +
                       std::to_string(get16(b.data() + 2));
                 }
                 if (details && tag == 9) {
                   if (b.size() != 8)
                     return false;
                   result.sequence = get64(b.data());
                 }
                 if (details && tag == 16 &&
                     !records(b, [&](unsigned field, auto v) {
                       if (field != 4)
                         return true;
                       std::string target;
                       if (!records(v, [&](unsigned k, auto value) {
                             if (k == 1 && value.size() == 1 &&
                                 value[0] == std::byte{1})
                               target = "WASM";
                             if (k == 3) {
                               if (!wire::valid_utf8(value))
                                 return false;
                               target = string_of(value);
                             }
                             return true;
                           }))
                         return false;
                       if (!target.empty() &&
                           std::find(result.targets.begin(),
                                     result.targets.end(),
                                     target) == result.targets.end())
                         result.targets.push_back(std::move(target));
                       return true;
                     }))
                   return false;
                 if (details && tag == 18) {
                   std::string name, scope;
                   bool required = false;
                   if (!records(b, [&](unsigned k, auto value) {
                         if (k == 1 || k == 3) {
                           if (!wire::valid_utf8(value))
                             return false;
                           (k == 1 ? name : scope) = string_of(value);
                         }
                         if (k == 2) {
                           if (value.size() != 1)
                             return false;
                           required = value[0] != std::byte{0};
                         }
                         return true;
                       }))
                     return false;
                   result.permissions.push_back(
                       name + (scope.empty() ? "" : " (" + scope + ")") +
                       (required ? " · 必需" : " · 可选"));
                 }
                 if (tag == 17) {
                   std::string path;
                   uint64_t bytes = 0;
                   std::span<const std::byte> digest;
                   if (!records(b, [&](unsigned field, auto value) {
                         if (field == 1)
                           path = string_of(value);
                         if (field == 3)
                           digest = value;
                         if (field == 2) {
                           if (value.size() != 8)
                             return false;
                           bytes = get64(value.data());
                         }
                         return true;
                       }))
                     return false;
                   if (!icon.empty() && path == icon) {
                     index = result.files;
                     icon_size = bytes;
                   }
                   if (output) {
                     if (!valid_zip_path(path) ||
                         std::count(path.begin(), path.end(), '/') > 8 ||
                         path.size() + output->directory.size() + 1 > 255 ||
                         digest.size() != 32 ||
                         bytes > result.unpacked - declared_bytes)
                       return false;
                     declared_bytes += bytes;
                     entries.push_back({std::move(path), bytes});
                     memcpy(entries.back().digest.data(), digest.data(),
                            digest.size());
                   }
                   ++result.files;
                 }
                 return true;
               }) ||
      result.files != count || result.id.empty())
    co_return malformed;
  if (!output &&
      (details || index == UINT32_MAX || !icon_size || icon_size > 131072))
    co_return result;
  if (output) {
    if (declared_bytes != result.unpacked || get32(&h[20]) != 108 ||
        get32(&h[24]) != 108)
      co_return malformed;
    if (auto r = co_await write_metadata(*output, "manifest.pxm", manifest); !r)
      co_return std::unexpected(r.error());
    Bytes signature(get32(&h[20]));
    if (!read_exact(file, signature) || memcmp(signature.data(), "PXAS", 4))
      co_return malformed;
    if (auto r = co_await write_metadata(*output, "signature.pxs", signature);
        !r)
      co_return std::unexpected(r.error());
  }
  Bytes{}.swap(manifest);
  const unsigned block = 1u << log;
  Bytes packed, decoded;
  std::set<std::string> directories;
  for (unsigned i = 0; i < (output ? count : index + 1); ++i) {
    if (output && output->cancelled)
      co_return std::unexpected(Error::cancelled);
    std::array<std::byte, 16> record;
    if (size - pos < 16 || pos > INT64_MAX || !(co_await file.seek(pos)) ||
        !read_exact(file, record) || get16(record.data()) != i ||
        get16(&record[2]))
      co_return malformed;
    uint64_t encoded = get64(&record[8]);
    pos += 16;
    if (encoded > size - pos)
      co_return malformed;
    pos += encoded;
    if (!output && i != index)
      continue;
    uint64_t remaining = output ? entries[i].size : icon_size;
    unsigned chunks = get32(&record[4]);
    if (chunks != remaining / block + bool(remaining % block))
      co_return malformed;
    File destination;
    if (output) {
      const auto path = output->directory + "/" + entries[i].path;
      size_t slash = output->directory.size();
      while ((slash = path.find('/', slash + 1)) != path.npos) {
        auto parent = path.substr(0, slash);
        if (directories.insert(parent).second) {
          if (auto r = co_await output->ctx.fs().make_directory(parent); !r)
            co_return std::unexpected(r.error());
        }
      }
      auto f = co_await output->ctx.fs().open(
          path, OpenMode::write | OpenMode::create | OpenMode::exclusive);
      if (!f)
        co_return std::unexpected(f.error());
      destination = std::move(*f);
    } else
      result.icon.reserve(remaining);
    picosha2::hash256_one_by_one digest;
    for (unsigned k = 0; k < chunks; ++k) {
      std::array<std::byte, 4> lengths;
      if (encoded < 4 || !read_exact(file, lengths))
        co_return malformed;
      unsigned stored = get16(lengths.data()), raw = get16(&lengths[2]);
      if (!stored || stored > raw || stored > encoded - 4 ||
          raw != std::min<uint64_t>(block, remaining))
        co_return malformed;
      decoded.resize(raw);
      if (stored == raw) {
        if (!read_exact(file, decoded))
          co_return malformed;
      } else {
        packed.resize(stored);
        if (!read_exact(file, packed) ||
            !(codec == 1 ? lz4(packed, decoded)
                         : codec == 2 && inflate_block(packed, decoded)))
          co_return malformed;
      }
      if (output) {
        const auto *data =
            reinterpret_cast<const unsigned char *>(decoded.data());
        digest.process(data, data + raw);
        if (auto r = write_all(destination, decoded); !r)
          co_return std::unexpected(r.error());
        if (auto r = co_await output->ctx.clock().yield(); !r)
          co_return std::unexpected(r.error());
        if (output->cancelled)
          co_return std::unexpected(Error::cancelled);
      } else
        result.icon.insert(result.icon.end(), decoded.begin(), decoded.end());
      encoded -= 4 + stored;
      remaining -= raw;
    }
    if (encoded || remaining)
      co_return malformed;
    if (output) {
      std::array<unsigned char, 32> hash;
      digest.finish();
      digest.get_hash_bytes(hash.begin(), hash.end());
      if (hash != entries[i].digest)
        co_return malformed;
      if (auto r = destination.close(); !r)
        co_return std::unexpected(r.error());
    }
  }
  if (output && pos != size)
    co_return malformed;
  co_return result;
}

} // namespace files
