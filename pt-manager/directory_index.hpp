// SPDX-License-Identifier: MIT
#pragma once
#include <pxa/fs.hpp>
#include <algorithm>
#include <vector>

namespace files {
enum class Kind : uint8_t { folder, image, package, text, archive, audio, video, binary };
struct Item {
    pxa::DirectoryEntry entry;
    Kind kind;
    bool selected = false, attempted = false;
};
enum class Order : uint8_t { fast, ascending, descending, large, small };

struct SortKey {
    std::string_view name;
    uint64_t size;
    Kind kind;
};
inline SortKey sort_key(const Item &item) { return {item.entry.name(), item.entry.info.size, item.kind}; }
inline bool ordered(SortKey a, SortKey b, Order order) {
    if ((a.kind == Kind::folder) != (b.kind == Kind::folder))
        return a.kind == Kind::folder;
    if (a.kind != Kind::folder && a.size != b.size && (order == Order::large || order == Order::small))
        return order == Order::large ? a.size > b.size : a.size < b.size;
    return order == Order::descending ? a.name > b.name : a.name < b.name;
}
// Offsets survive growth of the shared name buffer. Only the visible page needs owned strings.
class DirectoryIndex {
    struct Row {
        uint64_t size;
        uint16_t offset, length;
        Kind kind;
    };
    static constexpr size_t max_names = 32768, max_rows = 2048;
    std::vector<Row> rows;
    std::vector<char> names;
    SortKey key(const Row &r) const { return {{names.data() + r.offset, r.length}, r.size, r.kind}; }

  public:
    size_t size() const { return rows.size(); }
    bool append(SortKey k) {
        if (rows.size() == max_rows || k.name.size() > max_names - names.size())
            return false;
        auto offset = names.size();
        if (offset + k.name.size() > names.capacity())
            names.reserve(std::min(
                max_names, std::max(offset + k.name.size(), std::max<size_t>(64, 2 * names.capacity()))));
        names.insert(names.end(), k.name.begin(), k.name.end());
        rows.push_back({k.size, uint16_t(offset), uint16_t(k.name.size()), k.kind});
        return true;
    }
    void sort(Order order) {
        std::sort(rows.begin(), rows.end(), [&](auto &a, auto &b) { return ordered(key(a), key(b), order); });
    }
    size_t find(std::string_view name) const {
        auto it = std::find_if(rows.begin(), rows.end(), [&](auto &r) { return key(r).name == name; });
        return size_t(it - rows.begin());
    }
    SortKey at(size_t i) const { return key(rows[i]); }
};
inline Item make_item(SortKey k) {
    return {{std::string(k.name),
             {k.kind == Kind::folder ? pxa::FileKind::directory : pxa::FileKind::regular, k.size}},
            k.kind};
}
} // namespace files
