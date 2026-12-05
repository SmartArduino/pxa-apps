// SPDX-License-Identifier: MIT
#include "preview.hpp"

namespace files {
using namespace pxa;
static uint16_t be16(const std::byte *p) { return (unsigned(p[0]) << 8) | unsigned(p[1]); }
static uint32_t be32(const std::byte *p) { return (uint32_t(be16(p)) << 16) | be16(p + 2); }
Task<std::string> image_info(File &file, uint64_t size) {
    constexpr auto invalid = std::unexpected(Error::protocol_error);
    std::array<std::byte, 33> h{};
    auto count = std::min<uint64_t>(size, h.size());
    if (!read_exact(file, std::span(h).first(count)))
        co_return invalid;
    uint32_t w = 0, ht = 0;
    std::string format, extra;
    if (count >= 33 && !memcmp(h.data(), "\x89PNG\r\n\x1a\n", 8) && be32(&h[8]) == 13 &&
        !memcmp(&h[12], "IHDR", 4)) {
        format = "PNG";
        w = be32(&h[16]);
        ht = be32(&h[20]);
        constexpr const char *colors[] = {"灰度", "", "RGB", "索引色", "灰度 + Alpha", "", "RGBA"};
        unsigned color = unsigned(h[25]);
        if (color > 6 || !colors[color][0])
            co_return invalid;
        extra =
            "色彩  " + std::string(colors[color]) + "\n位深  " + std::to_string(unsigned(h[24])) + " 位 / 样本";
    } else if (count >= 13 && (!memcmp(h.data(), "GIF87a", 6) || !memcmp(h.data(), "GIF89a", 6))) {
        format = {reinterpret_cast<const char *>(h.data()), 6};
        w = wire::get16(&h[6]);
        ht = wire::get16(&h[8]);
        if (unsigned(h[10]) & 128)
            extra = "全局调色板  " + std::to_string(2u << (unsigned(h[10]) & 7)) + " 色";
    } else if (count >= 4 && be16(h.data()) == 0xffd8) {
        format = "JPEG";
        uint64_t pos = 2;
        for (unsigned blocks = 0; pos + 4 <= size && blocks < 4096; ++blocks) {
            if (!(co_await file.seek(pos)) || !read_exact(file, std::span(h).first(2)) ||
                h[0] != std::byte{255})
                co_return invalid;
            auto m = unsigned(h[1]);
            pos += 2;
            if (m == 255) {
                --pos;
                continue;
            }
            if (m == 1 || (m >= 0xd0 && m <= 0xd7))
                continue;
            if (m == 0xda || m == 0xd9 || m == 0 || !read_exact(file, std::span(h).first(2)))
                co_return invalid;
            unsigned length = be16(h.data());
            if (length < 2 || length > size - pos)
                co_return invalid;
            if (m >= 0xc0 && m <= 0xcf && m != 0xc4 && m != 0xc8 && m != 0xcc) {
                if (length < 8 || !read_exact(file, std::span(h).first(6)))
                    co_return invalid;
                ht = be16(&h[1]);
                w = be16(&h[3]);
                if (length != 8 + 3 * unsigned(h[5]))
                    co_return invalid;
                extra = "位深  " + std::to_string(unsigned(h[0])) + " 位 / 样本\n分量  " +
                        std::to_string(unsigned(h[5]));
                if (m == 0xc0)
                    extra += "\n编码  基线 JPEG";
                if (m == 0xc2 || m == 0xc6 || m == 0xca || m == 0xce)
                    extra += "\n编码  渐进式 JPEG";
                break;
            }
            pos += length;
        }
    } else
        co_return std::unexpected(Error::unsupported);
    if (!w || !ht)
        co_return invalid;
    co_return "格式  " + format + "\n原始尺寸  " + std::to_string(w) + " × " + std::to_string(ht) + " 像素" +
        (extra.empty() ? "" : "\n" + extra);
}
} // namespace files
