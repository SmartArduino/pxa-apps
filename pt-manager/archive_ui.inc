// Included in Manager. Each pane keeps its own archive handle and directory index.
static bool zip_name(std::string_view name) {
    auto dot = name.rfind('.');
    if (dot == name.npos)
        return false;
    auto ext = lower(name.substr(dot + 1));
    return ext == "zip" || ext == "jar" || ext == "apk" || ext == "cbz";
}
Task<void> enter_archive(int s, const Item &item) {
    auto &p = panes[s];
    auto f = co_await open(s, p.child(item.entry.name()), OpenMode::read);
    if (!f)
        co_return std::unexpected(f.error());
    auto arc = co_await open_zip(*ctx, std::move(*f), item.entry.info.size);
    if (!arc)
        co_return std::unexpected(arc.error());
    arc->name = item.entry.bytes;
    p.archive.emplace(std::move(*arc));
    p.cursor.close();
    p.cursor_root.close();
    p.lookahead.reset();
    p.filter.clear();
    co_return co_await scan(s);
}
Task<void> unpack_file(Archive &arc, const std::string &member, const std::string &dest, OpenMode mode) {
    auto f = co_await ctx->fs().open(dest, mode);
    if (!f)
        co_return std::unexpected(f.error());
    auto r = co_await unzip(*ctx, arc, member, f->handle(), cancelled);
    auto closed = f->close();
    co_return r ? closed : r;
}
Task<File> readable(int s, const Item &item) {
    auto &p = panes[s];
    if (!p.archive)
        co_return co_await open(s, p.child(item.entry.name()), OpenMode::read);
    auto member = join(p.archive->inside, item.entry.name());
    if (auto r = co_await unpack_file(*p.archive, member, "member.tmp",
                                      OpenMode::write | OpenMode::create | OpenMode::truncate);
        !r)
        co_return std::unexpected(r.error());
    co_return co_await ctx->fs().open("member.tmp");
}
Task<void> build_extracted_tree(Archive &arc, const std::string &base) {
    std::string prefix = base.empty() ? "" : base + "/";
    for (auto it = arc.entries.lower_bound(prefix); it != arc.entries.end() && it->first.starts_with(prefix);
         ++it) {
        if (cancelled)
            co_return std::unexpected(Error::cancelled);
        std::string dest = join("copy.tree", std::string_view(it->first).substr(prefix.size()));
        status = "解压  " + it->first;
        refresh();
        if (it->second.directory) {
            if (auto r = co_await ctx->fs().make_directory(dest); !r)
                co_return r;
        } else if (auto r = co_await unpack_file(arc, it->first, dest, exclusive); !r)
            co_return r;
    }
    co_return Result<void>{};
}
Task<void> extract_one(int d, Archive &arc, std::string member, std::string leaf, bool folder) {
    auto &dest = panes[d];
    if (dest.root) {
        if (folder)
            co_return std::unexpected(Error::unsupported);
        auto staged = co_await stage(d, leaf);
        if (!staged)
            co_return std::unexpected(staged.error());
        auto r = co_await unzip(*ctx, arc, member, staged->handle(), cancelled);
        if (!r)
            co_return r;
        co_return publish(staged->handle(), arc.entries.find(member)->second.size);
    }
    auto to = private_path(dest.child(leaf));
    if (auto exists = co_await ctx->fs().stat(to); exists)
        co_return std::unexpected(Error::busy);
    else if (exists.error() != Error::not_found)
        co_return std::unexpected(exists.error());
    if (folder) {
        if (auto r = co_await clear_tree("copy.tree"); !r)
            co_return r;
        if (auto r = co_await ctx->fs().make_directory("copy.tree"); !r)
            co_return r;
        auto r = co_await build_extracted_tree(arc, member);
        if (r)
            r = co_await ctx->fs().rename("copy.tree", to);
        if (!r)
            (void)co_await clear_tree("copy.tree");
        co_return r;
    }
    auto r = co_await unpack_file(arc, member, "transfer.tmp",
                                  OpenMode::write | OpenMode::create | OpenMode::truncate);
    if (r)
        r = co_await ctx->fs().rename("transfer.tmp", to);
    if (!r)
        (void)co_await ctx->fs().remove("transfer.tmp");
    co_return r;
}
Task<void> extract(Action a) {
    int s = active, d = 1 - s;
    auto &p = panes[s];
    auto &dest = panes[d];
    if (!p.archive || dest.archive || !dest.writable)
        co_return std::unexpected(Error::denied);
    auto &arc = *p.archive;
    auto indices = selected();
    bool all = a == Action::extract_all;
    if (dest.root && ((all && std::any_of(arc.entries.begin(), arc.entries.end(),
                                          [](auto &pair) { return pair.second.directory; })) ||
                      (!all && std::any_of(indices.begin(), indices.end(),
                                           [&](int i) { return p.rows[i].kind == Kind::folder; })))) {
        status = "设备目录仅支持解压单个文件；请在另一栏选择文件空间";
        co_return Result<void>{};
    }
    extracting = true;
    size_t done = 0;
    Result<void> ok{};
    if (all && !dest.root) {
        auto dot = arc.name.rfind('.');
        auto leaf = dot == 0 ? arc.name + "-解压" : arc.name.substr(0, dot);
        ok = co_await extract_one(d, arc, "", std::move(leaf), true);
    } else if (all) {
        for (const auto &[name, e] : arc.entries) {
            status = "解压  " + name;
            refresh();
            ok = co_await extract_one(d, arc, name, name, false);
            if (!ok)
                break;
            ++done;
        }
    } else {
        for (int i : indices) {
            auto &item = p.rows[i];
            status = "解压  " + item.entry.bytes;
            refresh();
            ok = co_await extract_one(d, arc, join(arc.inside, item.entry.name()), item.entry.bytes,
                                      item.kind == Kind::folder);
            if (!ok)
                break;
            ++done;
            item.selected = false;
        }
    }
    extracting = false;
    auto refreshed = co_await scan(d);
    status = ok ? "解压完成"
                : (done ? std::to_string(done) + " 项已解压 · " : "") + std::string(explain(ok.error()));
    co_return refreshed;
}

Task<void> extract_external() {
    auto selected_items = selected();
    if (selected_items.size() != 1)
        co_return std::unexpected(Error::bad_state);
    auto r = co_await enter_archive(active, panes[active].rows[selected_items[0]]);
    if (!r)
        co_return r;
    co_return co_await extract(Action::extract_all);
}

Task<void> unpack_selected(int side, int index) {
    auto &p = panes[side];
    auto &item = p.rows[index];
    const auto name = item.entry.bytes + ".解包";
    auto file = co_await readable(side, item);
    if (!file)
        co_return std::unexpected(file.error());
    extracting = true;
    auto ready = co_await clear_tree("copy.tree");
    if (ready)
        ready = co_await ctx->fs().make_directory("copy.tree");
    if (ready) {
        PackageOutput output{*ctx, cancelled, "copy.tree"};
        status = "正在解包 " + item.entry.bytes;
        refresh();
        auto package = co_await read_package(*file, item.entry.info.size, false, &output);
        if (!package)
            ready = std::unexpected(package.error());
    }
    file->close();
    if (p.archive)
        (void)co_await ctx->fs().remove("member.tmp");
    if (ready)
        ready = co_await ctx->fs().rename("copy.tree", private_path(name));
    extracting = false;
    if (!ready) {
        (void)co_await clear_tree("copy.tree");
        co_return ready;
    }
    status = "已解包到文件空间 /" + name;
    co_return co_await visit(1 - side, Location{{}, name});
}
