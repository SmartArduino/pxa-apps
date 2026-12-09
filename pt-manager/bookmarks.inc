// Included in Manager. Store grant IDs and relative paths, never open handles.
std::string bookmark_key(size_t i) { return "bookmark." + std::to_string(i); }
Task<void> load_bookmarks() {
    for (size_t i = 0; i < bookmarks.size(); ++i) {
        std::array<std::byte, 272> data{};
        auto n = co_await ctx->storage().get(bookmark_key(i), data);
        if (!n || *n <= 17)
            continue;
        std::string path(reinterpret_cast<const char *>(data.data() + 17), *n - 17);
        if (!fs_detail::valid_path(path))
            continue;
        Bookmark b;
        b.folder = data[16] == std::byte{1};
        std::copy_n(data.begin(), 16, b.place.grant.begin());
        b.place.path = std::move(path);
        bookmarks[i] = std::move(b);
    }
    co_return Result<void>{};
}
auto bookmark_match(const Location &where) {
    return std::find_if(bookmarks.begin(), bookmarks.end(), [&](auto &b) {
        return b && b->place.grant == where.grant && b->place.path == where.path;
    });
}
Location item_location(const Item &item) {
    auto place = location(active);
    place.path = join(place.path, item.entry.name());
    return place;
}
Task<void> remove_bookmark(size_t slot) {
    if (auto r = co_await ctx->storage().remove(bookmark_key(slot)); !r)
        co_return r;
    bookmarks[slot].reset();
    status = "已移除书签";
    co_return Result<void>{};
}
Task<void> toggle_bookmark() {
    const auto &item = panes[active].rows[selected().front()];
    auto place = item_location(item);
    if (!fs_detail::valid_path(place.path))
        co_return std::unexpected(Error::invalid_argument);
    auto pos = bookmark_match(place);
    if (pos != bookmarks.end()) {
        co_return co_await remove_bookmark(pos - bookmarks.begin());
    } else {
        pos = std::find(bookmarks.begin(), bookmarks.end(), std::nullopt);
        if (pos == bookmarks.end()) {
            status = "书签已满，请先移除一个";
            co_return Result<void>{};
        }
        Bytes data(17 + place.path.size());
        std::copy(place.grant.begin(), place.grant.end(), data.begin());
        data[16] = std::byte(item.kind == Kind::folder);
        memcpy(data.data() + 17, place.path.data(), place.path.size());
        if (auto r = co_await ctx->storage().set(bookmark_key(pos - bookmarks.begin()), data); !r)
            co_return r;
        *pos = Bookmark{std::move(place), item.kind == Kind::folder};
        status = "已添加书签";
    }
    co_return Result<void>{};
}
void bookmark_menu() {
    choices.clear();
    bookmark_slots.clear();
    panel = false;
    for (size_t i = 0; i < bookmarks.size(); ++i)
        if (bookmarks[i]) {
            choices.emplace_back(Action::go_bookmark, bookmarks[i]->place.path);
            bookmark_slots.push_back(i);
        }
    if (choices.empty()) {
        status = "暂无书签";
        screen = Screen::list;
        refresh();
    } else
        show(Screen::menu);
}
Task<void> visit_bookmark(size_t slot) {
    auto b = *bookmarks[slot];
    int s = active;
    auto &p = panes[s];
    if (b.place.grant != std::array<std::byte, 16>{}) {
        if (auto r = co_await get_permission(); !r)
            co_return r;
    }
    auto split = b.place.path.rfind('/');
    auto name = b.place.path.substr(split == std::string::npos ? 0 : split + 1);
    b.place.path.resize(split == std::string::npos ? 0 : split);
    if (auto r = co_await visit(s, std::move(b.place), -1, name); !r)
        co_return r;
    int row = p.row_index(name);
    if (row < 0)
        co_return std::unexpected(Error::not_found);
    co_return co_await open_item(s, row);
}
