// SPDX-License-Identifier: MIT
#include "archive.hpp"
#include "preview.hpp"
#include "../browser/vendor/zlib/zlib.h"

namespace files {
using namespace pxa;
using wire::get16;
using wire::get32;
constexpr auto malformed = std::unexpected(Error::protocol_error);
constexpr auto unsupported = std::unexpected(Error::unsupported);
constexpr auto limited = std::unexpected(Error::limit_exceeded);

struct Inflater {
    z_stream z{};
    bool start() {
        z.zalloc = [](voidpf, uInt n, uInt size) -> voidpf { return calloc(n, size); };
        z.zfree = [](voidpf, voidpf p) { free(p); };
        return inflateInit2(&z, -MAX_WBITS) == Z_OK;
    }
    ~Inflater() {
        if (z.state)
            inflateEnd(&z);
    }
};
bool inflate_block(std::span<const std::byte> input, std::span<std::byte> output) {
    Inflater d;
    if (!d.start())
        return false;
    d.z.next_in = reinterpret_cast<const Bytef *>(input.data());
    d.z.avail_in = input.size();
    d.z.next_out = reinterpret_cast<Bytef *>(output.data());
    d.z.avail_out = output.size();
    return inflate(&d.z, Z_FINISH) == Z_STREAM_END && !d.z.avail_in && !d.z.avail_out;
}

bool valid_zip_path(std::string_view path) {
    // Both private and FAT destinations must interpret the exact same components.
    if (!fs_detail::valid_path(path) || path.find_first_of(":*?\"<>|") != path.npos)
        return false;
    for (size_t k = 0; k < path.size(); ++k)
        if ((path[k] == ' ' || path[k] == '.') && (k + 1 == path.size() || path[k + 1] == '/'))
            return false;
    return true;
}
Task<Archive> open_zip(Context &ctx, File file, uint64_t size) {
    if (size < 22)
        co_return malformed;
    if (size > UINT32_MAX)
        co_return unsupported;
    // The usual no-comment ZIP needs only its final 22 bytes to locate the index.
    Bytes end(22);
    if (!(co_await file.seek(size - 22)) || !read_exact(file, end))
        co_return malformed;
    if (get32(end.data()) != 0x06054b50 || get16(&end[20])) {
        end.resize(std::min<uint64_t>(size, 65557));
        if (!(co_await file.seek(size - end.size())) || !read_exact(file, end))
            co_return malformed;
    }
    size_t pos = end.size() - 22;
    while (get32(&end[pos]) != 0x06054b50 || get16(&end[pos + 20]) != end.size() - pos - 22) {
        if (!pos)
            co_return malformed;
        --pos;
    }
    const auto *e = end.data() + pos;
    unsigned count = get16(e + 10), bytes = get32(e + 12), offset = get32(e + 16);
    if (get32(e + 4) || get16(e + 8) != count || count == 65535 || offset == UINT32_MAX)
        co_return unsupported;
    if (count > 2048 || bytes > 320 * 1024)
        co_return limited;
    if (uint64_t(offset) + bytes != size - end.size() + pos)
        co_return malformed;
    Bytes{}.swap(end);
    if (!(co_await file.seek(offset)))
        co_return malformed;
    Bytes index(bytes);
    for (size_t i = 0; i < bytes; i += 16384) {
        auto part = std::span(index).subspan(i, std::min<size_t>(16384, bytes - i));
        if (auto r = read_exact(file, part); !r)
            co_return std::unexpected(r.error());
        if (auto r = co_await ctx.clock().yield(); !r)
            co_return std::unexpected(r.error());
    }
    Archive result;
    result.data_end = offset;
    auto rest = std::span<const std::byte>(index);
    size_t path_bytes = 0;
    for (unsigned i = 0; i < count; ++i) {
        auto h = rest.data();
        if (rest.size() < 46 || get32(h) != 0x02014b50)
            co_return malformed;
        unsigned n = get16(h + 28), len = 46 + n + get16(h + 30) + get16(h + 32);
        if (len > rest.size() || !n)
            co_return malformed;
        if (get16(h + 34))
            co_return unsupported;
        if (n > 256)
            co_return limited;
        std::string path(reinterpret_cast<const char *>(h + 46), n);
        uint32_t attr = get32(h + 38), mode = (attr >> 16) & 0170000;
        bool dir = path.back() == '/';
        if (dir)
            path.pop_back();
        if (!valid_zip_path(path))
            co_return unsupported;
        if ((mode && mode != 0040000 && mode != 0100000) || (mode == 0040000 && !dir))
            co_return unsupported;
        ZipEntry entry{get32(h + 20), get32(h + 24), get32(h + 16),
                       get32(h + 42), get16(h + 10), get16(h + 8),
                       get16(h + 14), get16(h + 12), dir};
        if (entry.offset >= offset || (dir && entry.size))
            co_return malformed;
        auto [it, fresh] = result.entries.try_emplace(path, entry);
        if (!fresh) {
            if (!it->second.implicit || !dir)
                co_return malformed;
            it->second = entry;
        } else
            path_bytes += path.size();
        for (auto slash = path.rfind('/'); slash != path.npos; slash = path.rfind('/')) {
            path.resize(slash);
            auto [parent, added] = result.entries.try_emplace(path);
            if (!added) {
                if (!parent->second.directory)
                    co_return malformed;
                break;
            }
            parent->second.directory = parent->second.implicit = true;
            path_bytes += path.size();
        }
        if (result.entries.size() > 2048 || path_bytes > 100 * 1024)
            co_return limited;
        rest = rest.subspan(len);
    }
    if (!rest.empty())
        co_return malformed;
    result.source = std::move(file);
    co_return result;
}

Task<void> unzip(Context &ctx, Archive &archive, const std::string &name, uint64_t output,
                 const bool &cancelled) {
    const auto it = archive.entries.find(name);
    if (it == archive.entries.end())
        co_return std::unexpected(Error::not_found);
    const auto &e = it->second;
    if (e.directory || (e.flags & ~(0x800u | 8u | 6u)) || (e.method != 0 && e.method != 8))
        co_return unsupported;
    auto &file = archive.source;
    std::array<std::byte, 30> head;
    if (!(co_await file.seek(e.offset)) || !read_exact(file, head) || get32(head.data()) != 0x04034b50 ||
        get16(&head[6]) != e.flags || get16(&head[8]) != e.method || get16(&head[26]) != name.size())
        co_return malformed;
    auto start = uint64_t(e.offset) + 30 + name.size() + get16(&head[28]);
    if (start + e.packed > archive.data_end || (e.method == 0 && e.packed != e.size))
        co_return malformed;
    Bytes local(name.size());
    if (!read_exact(file, local) || memcmp(local.data(), name.data(), name.size()))
        co_return malformed;
    if (!(e.flags & 8) &&
        (get32(&head[14]) != e.crc || get32(&head[18]) != e.packed || get32(&head[22]) != e.size))
        co_return malformed;
    if (!(co_await file.seek(start)))
        co_return malformed;
    Bytes in(4096), out(4096);
    Inflater d;
    if (e.method && !d.start())
        co_return std::unexpected(Error::resource_limit);
    uint32_t left = e.packed, written = 0, crc = 0;
    unsigned blocks = 0;
    for (;;) {
        if (cancelled)
            co_return std::unexpected(Error::cancelled);
        if (!d.z.avail_in && left) {
            auto part = std::span(in).first(std::min<size_t>(in.size(), left));
            if (auto r = read_exact(file, part); !r)
                co_return r;
            left -= part.size();
            d.z.next_in = reinterpret_cast<const Bytef *>(in.data());
            d.z.avail_in = part.size();
        }
        std::span<std::byte> data;
        bool finished = false;
        if (e.method) {
            d.z.next_out = reinterpret_cast<Bytef *>(out.data());
            d.z.avail_out = out.size();
            unsigned before = d.z.avail_in;
            auto code = inflate(&d.z, Z_NO_FLUSH);
            finished = code == Z_STREAM_END;
            data = std::span(out).first(out.size() - d.z.avail_out);
            if (!finished && (code != Z_OK || (data.empty() && d.z.avail_in == before)))
                co_return malformed;
        } else {
            data = std::span(in).first(d.z.avail_in);
            d.z.avail_in = 0;
            finished = !left;
        }
        if (data.size() > e.size - written)
            co_return malformed;
        crc = crc32(crc, reinterpret_cast<const Bytef *>(data.data()), data.size());
        written += data.size();
        while (!data.empty()) {
            auto n = ctx.transport().io(output, 2, data);
            if (!n)
                co_return std::unexpected(n.error());
            if (!*n || *n > data.size())
                co_return std::unexpected(Error::io_error);
            data = data.subspan(*n);
        }
        if (finished)
            break;
        if (++blocks % 4 == 0)
            if (auto r = co_await ctx.clock().yield(); !r)
                co_return r;
    }
    if (left || d.z.avail_in || written != e.size || crc != e.crc)
        co_return malformed;
    co_return Result<void>{};
}
} // namespace files
