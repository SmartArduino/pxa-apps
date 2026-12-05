// SPDX-License-Identifier: MIT
// Pages are addressed in the original file. Variable-length replacements do not
// shift later source offsets until the complete file is atomically published.
uint64_t stride() const { return doc.hex ? 128 : edit_segment; }
uint64_t page_count() const { return doc.bytes ? (doc.bytes - 1) / stride() + 1 : 1; }
Task<File> document_source() { co_return co_await ctx->fs().open(doc.backup); }
struct WindowBytes {
    uint64_t offset;
    std::string data;
};
Task<WindowBytes> read_window(File &source, uint64_t index, uint64_t size, bool hex) {
    const uint64_t step = hex ? 128 : edit_segment;
    const auto nominal = index * step;
    const auto end = std::min(size, nominal + step);
    // At most one preceding byte and four following bytes resolve UTF-8 and CRLF boundaries.
    const auto start = nominal - (!hex && nominal != 0);
    const auto limit = hex ? end : std::min(size, end + 4);
    std::string data(limit - start, '\0');
    if (auto pos = co_await source.seek(start); !pos)
        co_return std::unexpected(pos.error());
    if (auto r = read_exact(source, std::as_writable_bytes(std::span(data))); !r)
        co_return std::unexpected(r.error());
    auto boundary = [&](uint64_t at) {
        size_t i = at - start;
        if (!hex && i && i < data.size()) {
            if (data[i] == '\n' && data[i - 1] == '\r')
                ++i;
            else
                while (i < data.size() && (uint8_t(data[i]) & 0xc0) == 0x80)
                    ++i;
        }
        return i;
    };
    auto begin = boundary(nominal), finish = boundary(end);
    data.resize(finish);
    data.erase(0, begin);
    co_return WindowBytes{start + begin, std::move(data)};
}
struct TextWindow {
    std::string text;
    bool bom = false, crlf = false, mixed = false;
};
static std::optional<TextWindow> decode_window(std::string_view raw, bool first) {
    if (raw.find('\0') != raw.npos || !wire::valid_utf8(text_bytes(raw)))
        return {};
    TextWindow window;
    if (first && raw.starts_with("\xef\xbb\xbf")) {
        window.bom = true;
        raw.remove_prefix(3);
    }
    window.text.reserve(raw.size());
    bool lf = false;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\r' && i + 1 < raw.size() && raw[i + 1] == '\n') {
            window.crlf = true;
            ++i;
        } else if (raw[i] == '\n')
            lf = true;
        else if (raw[i] == '\r')
            window.mixed = true;
        window.text += raw[i];
    }
    window.mixed |= lf && window.crlf;
    return window;
}
bool stash_window(bool saving = false) {
    capture_edit();
    if (doc.value == doc.clean_display) {
        doc.patches.erase(doc.index);
        return true;
    }
    if (doc.mixed) {
        doc.message = "本页换行混合，可用十六进制编辑";
        return false;
    }
    auto bytes = encoded_page();
    if (!bytes) {
        doc.message = "每个字节须为两位十六进制数";
        return false;
    }
    if (*bytes == doc.original) {
        doc.patches.erase(doc.index);
        return true;
    }
    if (!saving) {
        size_t used = doc.original.size() + bytes->size();
        for (const auto &[i, p] : doc.patches)
            if (i != doc.index)
                used += p.before.size() + p.after.size() + sizeof(Patch) + 64;
        if (used > document_limit) {
            doc.message = "修改缓存已满，请先保存";
            return false;
        }
    }
    doc.patches[doc.index] = {doc.offset, doc.original, std::move(*bytes)};
    return true;
}
Task<void> show_window(File &source, uint64_t index) {
    auto found = doc.patches.find(index);
    WindowBytes raw;
    if (found != doc.patches.end())
        raw = {found->second.offset, found->second.before};
    else {
        auto next = co_await read_window(source, index, doc.bytes, doc.hex);
        if (!next)
            co_return std::unexpected(next.error());
        raw = std::move(*next);
    }
    const auto &edited = found == doc.patches.end() ? raw.data : found->second.after;
    std::string display, clean;
    if (doc.hex) {
        clean = format_hex(raw.data);
        display = found == doc.patches.end() ? clean : format_hex(edited);
    } else {
        auto original = decode_window(raw.data, index == 0);
        if (!original)
            co_return std::unexpected(Error::unsupported);
        doc.bom = original->bom;
        doc.crlf = original->crlf;
        doc.mixed = original->mixed;
        clean = std::move(original->text);
        if (found != doc.patches.end()) {
            auto modified = decode_window(edited, index == 0);
            if (!modified)
                co_return std::unexpected(Error::protocol_error);
            display = std::move(modified->text);
        } else
            display = clean;
    }
    doc.offset = raw.offset;
    doc.index = index;
    doc.original = std::move(raw.data);
    doc.clean_display = std::move(clean);
    doc.value = std::move(display);
    document_input.set(doc.value);
    doc.changed = doc.draft_dirty || !doc.patches.empty();
    doc.message.clear();
    co_return Result<void>{};
}
Task<void> turn_window(uint64_t index) {
    if (!stash_window())
        co_return Result<void>{};
    auto src = co_await document_source();
    if (!src)
        co_return std::unexpected(src.error());
    co_return co_await show_window(*src, index);
}
Task<void> jump_window(std::string value) {
    screen = Screen::document;
    uint64_t page = 0;
    auto end = value.data() + value.size();
    auto parsed = std::from_chars(value.data(), end, page);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !page || page > page_count()) {
        doc.message = "页码范围 1 至 " + std::to_string(page_count());
        co_return Result<void>{};
    }
    co_return co_await turn_window(page - 1);
}
Task<void> find_window(std::string query) {
    screen = Screen::document;
    if (query.empty() || !stash_window())
        co_return Result<void>{};
    auto source = co_await document_source();
    if (!source)
        co_return std::unexpected(source.error());
    // Carry the previous query-length bytes and their source pages across boundaries.
    std::string tail;
    std::vector<uint64_t> pages;
    uint64_t pos = 0, next = query == doc.query ? doc.search_pos : 0;
    struct Hit {
        uint64_t page, after;
    };
    std::optional<Hit> first, chosen;
    for (uint64_t i = 0; i < page_count(); ++i) {
        if (cancelled)
            co_return std::unexpected(Error::cancelled);
        auto patch = doc.patches.find(i);
        std::string raw;
        if (patch != doc.patches.end())
            raw = patch->second.after;
        else {
            auto part = co_await read_window(*source, i, doc.bytes, doc.hex);
            if (!part)
                co_return std::unexpected(part.error());
            raw = std::move(part->data);
        }
        auto decoded = decode_window(raw, i == 0);
        if (!decoded)
            co_return std::unexpected(Error::unsupported);
        const auto retained = tail.size();
        tail += decoded->text;
        auto hit_at = [&](size_t at) {
            return Hit{at < retained ? pages[at] : i, pos - retained + at + query.size()};
        };
        if (!first) {
            auto at = tail.find(query);
            if (at != tail.npos)
                first = hit_at(at);
        }
        const uint64_t start = pos - retained;
        if (next <= start + tail.size()) {
            auto at = tail.find(query, size_t(next > start ? next - start : 0));
            if (at != tail.npos) {
                chosen = hit_at(at);
                break;
            }
        }
        size_t keep = std::min(query.size() - 1, tail.size());
        const size_t drop = tail.size() - keep;
        pages.erase(pages.begin(), pages.begin() + std::min(drop, retained));
        pages.resize(keep, i);
        tail.erase(0, drop);
        pos += decoded->text.size();
    }
    if (!chosen)
        chosen = first;
    doc.query = std::move(query);
    if (!chosen) {
        doc.message = "没有找到匹配文字";
        co_return Result<void>{};
    }
    auto r = co_await show_window(*source, chosen->page);
    if (r) {
        doc.search_pos = chosen->after;
        doc.message = "本页匹配：" + doc.query;
    }
    co_return r;
}
Result<void> write_handle(uint64_t dest, std::span<const std::byte> bytes) {
    while (!bytes.empty()) {
        auto chunk = bytes.first(std::min<size_t>(4096, bytes.size()));
        auto n = ctx->transport().io(dest, 2, {const_cast<std::byte *>(chunk.data()), chunk.size()});
        if (!n || !*n || *n > chunk.size())
            return std::unexpected(n ? Error::io_error : n.error());
        bytes = bytes.subspan(*n);
    }
    return {};
}
Task<void> write_windows(uint64_t destination) {
    auto file = co_await document_source();
    if (!file)
        co_return std::unexpected(file.error());
    auto size = co_await file->seek(0, SeekOrigin::end);
    if (!size || *size != doc.bytes)
        co_return std::unexpected(size ? Error::protocol_error : size.error());
    if (auto r = co_await file->seek(0); !r)
        co_return std::unexpected(r.error());
    uint64_t pos = 0;
    auto it = doc.patches.begin();
    while (pos < doc.bytes || it != doc.patches.end()) {
        if (cancelled)
            co_return std::unexpected(Error::cancelled);
        uint64_t until = it == doc.patches.end() ? doc.bytes : it->second.offset;
        if (pos < until) {
            auto block =
                std::span(transfer_buffer).first(std::min<uint64_t>(until - pos, transfer_buffer.size()));
            if (auto r = read_exact(*file, block); !r)
                co_return r;
            if (auto r = write_handle(destination, block); !r)
                co_return r;
            pos += block.size();
        } else {
            const auto &patch = it->second;
            auto old = std::span(transfer_buffer).first(patch.before.size());
            if (auto r = read_exact(*file, old); !r)
                co_return r;
            if (memcmp(old.data(), patch.before.data(), old.size()))
                co_return std::unexpected(Error::protocol_error);
            if (auto r = write_handle(destination, text_bytes(patch.after)); !r)
                co_return r;
            pos += old.size();
            ++it;
        }
        if (auto r = co_await ctx->clock().yield(); !r)
            co_return r;
    }
    co_return Result<void>{};
}
