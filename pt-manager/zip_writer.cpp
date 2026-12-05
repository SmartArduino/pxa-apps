// SPDX-License-Identifier: MIT
#include "zip_writer.hpp"
#include "archive.hpp"
#include "../browser/vendor/zlib/zlib.h"

namespace files {
using namespace pxa;
using wire::put16;
using wire::put32;
constexpr auto limit = std::unexpected(Error::limit_exceeded);
Result<void> ZipWriter::write(std::span<const std::byte> bytes) {
    if (bytes.size() >= UINT32_MAX - position)
        return limit;
    if (auto ok = write_all(output, bytes); !ok)
        return ok;
    position += bytes.size();
    return {};
}
struct Encoder {
    z_stream z{};
    bool start() {
        z.zalloc = [](voidpf, uInt n, uInt size) -> voidpf { return calloc(n, size); };
        z.zfree = [](voidpf, voidpf p) { free(p); };
        return deflateInit2(&z, 3, Z_DEFLATED, -15, 5, Z_DEFAULT_STRATEGY) == Z_OK;
    }
    ~Encoder() {
        if (z.state)
            deflateEnd(&z);
    }
};
Task<void> ZipWriter::append(Context &ctx, const std::string &path, File *input, uint64_t size,
                             const bool &cancelled) {
    const bool folder = input == nullptr;
    if (size >= UINT32_MAX || path.size() > 255 || count >= 2048 || path_bytes + path.size() > 100 * 1024)
        co_return limit;
    if (!valid_zip_path(path))
        co_return std::unexpected(Error::invalid_argument);
    std::string name = path + (folder ? "/" : "");
    auto names = std::as_bytes(std::span(name));
    uint32_t start = position, crc = 0, flags = folder ? 0x800 : 0x808, method = folder ? 0 : 8;
    std::array<std::byte, 30> h{};
    put32(h.data(), 0x04034b50);
    put16(&h[4], 20);
    put16(&h[6], flags);
    put16(&h[8], method);
    put16(&h[10], time);
    put16(&h[12], day);
    put16(&h[26], name.size());
    if (auto r = write(h); !r)
        co_return r;
    if (auto r = write(names); !r)
        co_return r;
    uint32_t data_start = position;
    if (input) {
        Encoder enc;
        if (!enc.start())
            co_return std::unexpected(Error::resource_limit);
        Bytes in(4096), out(4096);
        uint32_t total = 0;
        unsigned blocks = 0;
        for (;;) {
            if (cancelled)
                co_return std::unexpected(Error::cancelled);
            auto n = input->read(in);
            if (!n)
                co_return std::unexpected(n.error());
            if (*n > size - total || (!*n && total != size))
                co_return std::unexpected(Error::io_error);
            total += *n;
            enc.z.next_in = reinterpret_cast<const Bytef *>(in.data());
            enc.z.avail_in = *n;
            crc = crc32(crc, enc.z.next_in, *n);
            int result = Z_OK;
            do {
                enc.z.next_out = reinterpret_cast<Bytef *>(out.data());
                enc.z.avail_out = out.size();
                result = deflate(&enc.z, *n ? Z_NO_FLUSH : Z_FINISH);
                if (result != Z_OK && result != Z_STREAM_END)
                    co_return std::unexpected(Error::io_error);
                if (auto r = write(std::span(out).first(out.size() - enc.z.avail_out)); !r)
                    co_return r;
            } while (enc.z.avail_in || (!*n && result != Z_STREAM_END));
            if (!*n)
                break;
            if (++blocks % 4 == 0)
                if (auto r = co_await ctx.clock().yield(); !r)
                    co_return r;
        }
    }
    uint32_t packed = position - data_start;
    if (input) {
        std::array<std::byte, 16> desc;
        put32(desc.data(), 0x08074b50);
        put32(&desc[4], crc);
        put32(&desc[8], packed);
        put32(&desc[12], size);
        if (auto r = write(desc); !r)
            co_return r;
    }
    auto at = index.size();
    index.resize(at + 46 + names.size());
    auto *c = index.data() + at;
    put32(c, 0x02014b50);
    put16(c + 4, 20);
    put16(c + 6, 20);
    put16(c + 8, flags);
    put16(c + 10, method);
    put16(c + 12, time);
    put16(c + 14, day);
    put32(c + 16, crc);
    put32(c + 20, packed);
    put32(c + 24, size);
    put16(c + 28, names.size());
    put32(c + 38, folder ? 16 : 0);
    put32(c + 42, start);
    memcpy(c + 46, names.data(), names.size());
    ++count;
    path_bytes += path.size();
    co_return Result<void>{};
}
Result<void> ZipWriter::finish() {
    std::array<std::byte, 22> end{};
    put32(end.data(), 0x06054b50);
    put16(&end[8], count);
    put16(&end[10], count);
    put32(&end[12], index.size());
    put32(&end[16], position);
    if (auto r = write(index); !r)
        return r;
    return write(end);
}
} // namespace files
