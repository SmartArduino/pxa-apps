// Included in Manager. A separate reader leaves the visible pane's cursor available for paging.
struct Reader {
    Directory root;
    File file;
    Task<std::optional<DirectoryEntry>> next() { return root ? root.next() : file.next(); }
};
Task<Reader> directory_reader(int s, std::string path) {
    Reader r;
    auto &p = panes[s];
    if (p.root && path.empty()) {
        auto grant = co_await ctx->fs().open_grant(permission, p.grant);
        if (!grant)
            co_return std::unexpected(grant.error());
        r.root = std::move(*grant);
    } else {
        auto f = co_await open(s, path, dir_mode);
        if (!f)
            co_return std::unexpected(f.error());
        r.file = std::move(*f);
    }
    co_return r;
}
// Both passes use the same filters and ordering for ordinary and archived entries.
template <class Visitor> Task<void> sorted_entries(int s, Visitor &visit) {
    auto &p = panes[s];
    auto accept = [&](DirectoryEntry e) {
        if (matches_name(e.name(), p.filter)) {
            auto k = classify(e);
            visit(Item{std::move(e), k});
        }
    };
    if (p.archive) {
        const auto &arc = *p.archive;
        const auto prefix = arc.inside.empty() ? std::string{} : arc.inside + "/";
        unsigned n = 0;
        for (auto it = arc.entries.lower_bound(prefix);
             it != arc.entries.end() && it->first.starts_with(prefix); ++it) {
            auto name = std::string_view(it->first).substr(prefix.size());
            if (name.find('/') == name.npos)
                accept({std::string(name),
                        {it->second.directory ? FileKind::directory : FileKind::regular, it->second.size}});
            if (++n % 128 == 0) {
                if (auto r = co_await ctx->clock().yield(); !r)
                    co_return r;
            }
        }
    } else {
        auto reader = co_await directory_reader(s, p.path);
        if (!reader)
            co_return std::unexpected(reader.error());
        for (;;) {
            auto e = co_await reader->next();
            if (!e)
                co_return std::unexpected(e.error());
            if (!*e)
                break;
            accept(std::move(**e));
        }
    }
    co_return Result<void>{};
}
template <class Compare> static void keep_nearest(std::vector<Item> &heap, Item item, Compare before) {
    if (heap.size() == per_page) {
        if (!before(item, heap.front()))
            return;
        std::pop_heap(heap.begin(), heap.end(), before);
        heap.pop_back();
    }
    heap.push_back(std::move(item));
    std::push_heap(heap.begin(), heap.end(), before);
}
Task<void> page_around(int s, const Item &pivot) {
    auto &p = panes[s];
    auto less = [&](const Item &a, const Item &b) { return ordered(sort_key(a), sort_key(b), p.order); };
    auto reverse = [&](const Item &a, const Item &b) { return less(b, a); };
    std::vector<Item> previous, next;
    size_t rank = 0, total = 0;
    bool found = false;
    auto collect = [&](Item item) {
        ++total;
        if (item.entry.bytes == pivot.entry.bytes) {
            found = !less(item, pivot) && !less(pivot, item);
            return;
        }
        if (less(item, pivot)) {
            ++rank;
            keep_nearest(previous, std::move(item), reverse);
        } else
            keep_nearest(next, std::move(item), less);
    };
    if (auto r = co_await sorted_entries(s, collect); !r)
        co_return r;
    if (!found)
        co_return std::unexpected(Error::not_found);
    std::sort(previous.begin(), previous.end(), less);
    std::sort(next.begin(), next.end(), less);
    size_t prefix = rank % per_page;
    for (size_t i = previous.size() - prefix; i < previous.size(); ++i)
        p.rows.push_back(std::move(previous[i]));
    p.rows.push_back(pivot);
    for (auto &item : next) {
        if (p.rows.size() == per_page)
            break;
        p.rows.push_back(std::move(item));
    }
    p.page = rank / per_page;
    p.more = (p.page + 1) * per_page < total;
    co_return Result<void>{};
}
Task<void> sorted_page(int s, unsigned target, PageTurn turn, std::optional<Item> boundary,
                       std::string_view locate) {
    auto &p = panes[s];
    auto &idx = p.sorted_index;
    if (!idx.size()) {
        std::vector<Item> page;
        page.reserve(per_page);
        bool indexing = turn == PageTurn::reset;
        const bool backwards = turn == PageTurn::previous;
        auto before = [&](const Item &a, const Item &b) {
            return backwards ? ordered(sort_key(b), sort_key(a), p.order)
                             : ordered(sort_key(a), sort_key(b), p.order);
        };
        size_t count = 0;
        std::optional<Item> pivot;
        auto keep = [&](Item item) {
            if (!locate.empty() || (boundary && !before(*boundary, item)))
                return;
            ++count;
            keep_nearest(page, std::move(item), before);
        };
        auto collect = [&](Item item) {
            if (!locate.empty() && item.entry.bytes == locate)
                pivot = item;
            if (indexing) {
                if (idx.append(sort_key(item)))
                    return;
                if (locate.empty())
                    for (size_t i = 0; i < idx.size(); ++i)
                        keep(make_item(idx.at(i)));
                idx = {};
                indexing = false;
            }
            keep(std::move(item));
        };
        if (auto r = co_await sorted_entries(s, collect); !r) {
            idx = {};
            co_return r;
        }
        if (!p.archive)
            remember(s);
        if (!indexing) {
            if (!locate.empty()) {
                if (pivot) {
                    auto r = co_await page_around(s, *pivot);
                    if (r || r.error() != Error::not_found)
                        co_return r;
                }
                // If the match disappears, leave a usable first page in its parent.
                co_return co_await sorted_page(s, 0, PageTurn::reset, std::nullopt, {});
            }
            std::sort(page.begin(), page.end(),
                      [&](auto &a, auto &b) { return ordered(sort_key(a), sort_key(b), p.order); });
            p.rows = std::move(page);
            p.more = backwards || count > per_page;
            p.page = target;
            co_return Result<void>{};
        }
        idx.sort(p.order);
    }
    if (!locate.empty()) {
        size_t rank = idx.find(locate);
        if (rank < idx.size())
            target = rank / per_page;
        else
            target = 0;
    }
    size_t start = size_t(target) * per_page, end = std::min(start + per_page, idx.size());
    for (size_t i = start; i < end; ++i)
        p.rows.push_back(make_item(idx.at(i)));
    p.more = end < idx.size();
    p.page = target;
    co_return Result<void>{};
}
static constexpr const char *orders[] = {"快速浏览", "名称升序", "名称降序", "大小降序", "大小升序"};
const char *order_key(int s) const { return s ? "right.sort" : "left.sort"; }
void order_menu() {
    choices.clear();
    panel = false;
    for (unsigned i = 0; i < std::size(orders); ++i)
        choices.emplace_back(Action::set_order, orders[i]);
    screen = Screen::menu;
    refresh();
}
Task<void> set_order(int s, Order value) {
    std::array setting{std::byte(value)};
    if (auto r = co_await ctx->storage().set(order_key(s), setting); !r)
        co_return r;
    panes[s].order = value;
    co_return co_await scan(s);
}

static constexpr unsigned hit_limit = 256;
struct Hit {
    std::string path;
    Kind kind;
};
std::vector<Hit> hits;
std::string query, search_note;
unsigned result_page = 0;
bool search_running = false;
int result_rows() const { return std::max(1, (bottom() - list_top) / row_h); }
int result_pages() const { return std::max(1, (int(hits.size()) + result_rows() - 1) / result_rows()); }
bool add_hit(std::string path, Kind kind) {
    if (hits.size() == hit_limit) {
        search_note = "已显示前 256 项，可缩短搜索范围";
        return false;
    }
    hits.push_back({std::move(path), kind});
    refresh();
    return true;
}
Task<void> find_matches(int s, const std::string &needle) {
    auto &p = panes[s];
    if (p.archive) {
        auto &arc = *p.archive;
        auto prefix = arc.inside.empty() ? std::string{} : arc.inside + "/";
        unsigned inspected = 0;
        for (auto it = arc.entries.lower_bound(prefix);
             it != arc.entries.end() && it->first.starts_with(prefix); ++it) {
            if (cancelled)
                break;
            auto &path = it->first;
            auto leaf = std::string_view(path).substr(path.rfind('/') + 1);
            if (matches_name(leaf, needle)) {
                DirectoryEntry e{
                    std::string(leaf),
                    {it->second.directory ? FileKind::directory : FileKind::regular, it->second.size}};
                if (!add_hit(path, classify(e)))
                    break;
            }
            if (++inspected % 48 == 0) {
                if (auto r = co_await ctx->clock().yield(); !r)
                    co_return r;
            }
        }
    } else {
        struct Frame {
            std::string path;
            Reader reader;
        };
        auto root = co_await directory_reader(s, p.path);
        if (!root)
            co_return std::unexpected(root.error());
        std::vector<Frame> stack;
        stack.push_back({p.path, std::move(*root)});
        unsigned skipped = 0;
        while (!stack.empty() && !cancelled) {
            auto &frame = stack.back();
            auto next = co_await frame.reader.next();
            if (!next) {
                if (stack.size() == 1)
                    co_return std::unexpected(next.error());
                ++skipped;
                stack.pop_back();
                continue;
            }
            if (!*next) {
                stack.pop_back();
                continue;
            }
            auto &entry = **next;
            bool folder = entry.info.kind == FileKind::directory;
            bool match = matches_name(entry.name(), needle);
            if (!folder && !match)
                continue;
            auto path = join(frame.path, entry.name());
            if (match && !add_hit(path, classify(entry)))
                break;
            if (folder) {
                auto child = co_await directory_reader(s, path);
                if (child)
                    stack.push_back({std::move(path), std::move(*child)});
                else
                    ++skipped;
            }
        }
        if (skipped)
            search_note += (search_note.empty() ? "" : " · ") + std::to_string(skipped) + " 个目录未读取";
    }
    co_return Result<void>{};
}
Task<void> search(int s, std::string text) {
    if (text.empty())
        co_return std::unexpected(Error::invalid_argument);
    query = std::move(text);
    auto needle = lower(query);
    hits.clear();
    result_page = 0;
    search_note.clear();
    search_running = true;
    screen = Screen::results;
    refresh();
    auto r = co_await find_matches(s, needle);
    search_running = false;
    if (cancelled)
        search_note = "搜索已停止";
    if (!r)
        search_note = explain(r.error());
    co_return r;
}
Task<void> locate_hit(int s, std::string path) {
    auto &p = panes[s];
    auto slash = path.rfind('/');
    auto leaf = path.substr(slash + 1);
    auto parent = slash == path.npos ? std::string{} : path.substr(0, slash);
    if (p.archive)
        p.archive->inside = std::move(parent);
    else
        p.path = std::move(parent);
    p.filter.clear();
    if (auto r = co_await scan(s, 0, PageTurn::reset, leaf); !r)
        co_return r;
    p.focus = p.row_index(leaf);
    if (p.focus < 0)
        co_return std::unexpected(Error::not_found);
    p.scroll.layout(list_top, bottom(), row_h, 1 + p.rows.size() + (p.more || p.page));
    p.scroll.ensure(p.focus + 1);
    co_return Result<void>{};
}
