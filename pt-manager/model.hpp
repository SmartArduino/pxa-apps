// SPDX-License-Identifier: MIT
#pragma once
#include "archive.hpp"
#include "directory_index.hpp"
#include <pxa/fs.hpp>
#include "../common/media/scroll.hpp"
#include <cstdio>
#include <vector>
namespace files {
struct Style {
    const char *label;
    const char *glyph;
    uint32_t tint;
};
constexpr Style styles[] = {{"文件夹", "", 0xd59230ff},    {"图片", "IMG", 0x338674ff},
                            {"安装包", "PXA", 0x405eb7ff}, {"文本", "TXT", 0x4884a8ff},
                            {"压缩包", "ZIP", 0xad7541ff}, {"音频", "音", 0x885ca2ff},
                            {"视频", "影", 0xad5263ff},    {"文件", "BIN", 0x74828aff}};
inline char ascii_lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + ('a' - 'A')) : c; }
inline std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), ascii_lower);
    return out;
}
inline bool matches_name(std::string_view name, std::string_view folded) {
    return folded.empty() ||
           std::search(name.begin(), name.end(), folded.begin(), folded.end(),
                       [](char c, char expected) { return ascii_lower(c) == expected; }) != name.end();
}
inline Kind classify(const pxa::DirectoryEntry &e) {
    if (e.info.kind == pxa::FileKind::directory)
        return Kind::folder;
    auto dot = e.bytes.rfind('.');
    if (dot == e.bytes.npos)
        return Kind::binary;
    auto ext = e.name().substr(dot + 1);
    // All recognized extensions have one to four letters or digits.
    if (ext.empty() || ext.size() > 4 || ext.find('|') != ext.npos)
        return Kind::binary;
    char buffer[6] = {'|'};
    std::transform(ext.begin(), ext.end(), buffer + 1, ascii_lower);
    buffer[ext.size() + 1] = '|';
    std::string_view token(buffer, ext.size() + 2);
    auto has = [&](std::string_view list) { return list.find(token) != list.npos; };
    if (token == "|pxa|")
        return Kind::package;
    if (has("|png|jpeg|jpg|gif|"))
        return Kind::image;
    if (has("|txt|md|json|toml|xml|csv|log|ini|yaml|yml|h|cpp|c|js|py|sh|html|css|"))
        return Kind::text;
    if (has("|zip|apk|jar|cbz|7z|rar|gz|tar|"))
        return Kind::archive;
    if (has("|mp3|aac|ogg|opus|wav|flac|m4a|"))
        return Kind::audio;
    if (has("|mp4|mkv|avi|mov|webm|pxv|"))
        return Kind::video;
    return Kind::binary;
}
inline std::string size_text(uint64_t bytes) {
    char buf[32];
    if (bytes < 1024)
        return std::to_string(bytes) + " B";
    const char *unit = "KB";
    double n = double(bytes) / 1024;
    if (n >= 1024) {
        n /= 1024;
        unit = "MB";
    }
    if (n >= 1024) {
        n /= 1024;
        unit = "GB";
    }
    snprintf(buf, sizeof(buf), "%.1f %s", n, unit);
    return buf;
}
inline std::string join(const std::string &a, std::string_view b) {
    return a.empty() ? std::string(b) : a + "/" + std::string(b);
}
inline std::string clipped(std::string_view text, size_t count) {
    if (text.size() <= count)
        return std::string(text);
    while (count && (static_cast<unsigned char>(text[count]) & 0xc0) == 0x80)
        --count;
    return std::string(text.substr(0, count)) + "…";
}
struct Pane {
    Order order = Order::fast;
    int focus = -1;
    std::optional<Archive> archive;
    pxa::Directory root, cursor_root;
    pxa::File cursor;
    std::array<std::byte, 16> grant{};
    std::string path, filter;
    std::vector<Item> rows;
    int row_index(std::string_view name) const {
        auto it =
            std::find_if(rows.begin(), rows.end(), [&](const Item &item) { return item.entry.name() == name; });
        return it == rows.end() ? -1 : int(it - rows.begin());
    }
    DirectoryIndex sorted_index;
    struct RowLabel {
        std::string name, detail;
    };
    std::vector<RowLabel> labels;
    int label_width = -1;
    bool label_inline_detail = false;
    bool bar_drawn = false;
    std::optional<Item> lookahead;
    unsigned page = 0, revision = 0;
    bool more = false, writable = true, mutations = true, scoped_replace = false;
    media::SmoothList scroll;
    std::string child(std::string_view name) const { return join(path, name); }
    std::string label() const { return root ? "授权目录" : "文件空间"; }
    std::string location() const {
        auto v = label() + "/" + path;
        if (archive) {
            if (!v.ends_with("/"))
                v += "/";
            v += archive->name;
            if (!archive->inside.empty())
                v += "/" + archive->inside;
        }
        return v;
    }
};
} // namespace files
