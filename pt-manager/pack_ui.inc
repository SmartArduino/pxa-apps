// Included in Manager.
Task<void> pack_entry(int s, ZipWriter &writer, const std::string &name, const FileInfo &info) {
    if (info.kind == FileKind::directory)
        co_return co_await writer.append(*ctx, name, nullptr, 0, cancelled);
    auto src = co_await open(s, panes[s].child(name), OpenMode::read);
    if (!src)
        co_return std::unexpected(src.error());
    co_return co_await writer.append(*ctx, name, &*src, info.size, cancelled);
}
Task<void> pack_selection(int s, ZipWriter &writer) {
    auto &p = panes[s];
    for (auto i : selected()) {
        auto &item = p.rows[i];
        const auto &name = item.entry.bytes;
        status = "压缩  " + name;
        refresh();
        if (auto r = co_await pack_entry(s, writer, name, item.entry.info); !r)
            co_return r;
        if (item.kind != Kind::folder)
            continue;
        auto dir = co_await open(s, p.child(name), dir_mode);
        if (!dir)
            co_return std::unexpected(dir.error());
        std::vector<Walk> stack;
        stack.push_back({name, std::move(*dir)});
        while (!stack.empty()) {
            if (cancelled)
                co_return std::unexpected(Error::cancelled);
            auto &frame = stack.back();
            auto next = co_await frame.directory.next();
            if (!next)
                co_return std::unexpected(next.error());
            if (!*next) {
                stack.pop_back();
                continue;
            }
            const auto &entry = **next;
            auto rel = join(frame.relative, entry.name());
            if (auto r = co_await pack_entry(s, writer, rel, entry.info); !r)
                co_return r;
            if (entry.info.kind == FileKind::directory) {
                auto sub = co_await open(s, p.child(rel), dir_mode);
                if (!sub)
                    co_return std::unexpected(sub.error());
                stack.push_back({std::move(rel), std::move(*sub)});
            }
        }
    }
    co_return writer.finish();
}
Task<void> pack(std::string name) {
    auto &p = panes[active];
    if (!p.writable || p.archive || selected().empty())
        co_return std::unexpected(Error::denied);
    if (name.empty())
        co_return std::unexpected(Error::invalid_argument);
    if (!lower(name).ends_with(".zip"))
        name += ".zip";
    if (!fs_detail::valid_path(name) || name.find('/') != name.npos)
        co_return std::unexpected(Error::invalid_argument);
    auto to = private_path(p.child(name));
    if (!p.root) {
        auto existing = co_await ctx->fs().stat(to);
        if (existing)
            co_return std::unexpected(Error::busy);
        if (existing.error() != Error::not_found)
            co_return std::unexpected(existing.error());
    }
    auto f = co_await ctx->fs().open("archive.tmp", OpenMode::create | OpenMode::truncate | OpenMode::write);
    if (!f)
        co_return std::unexpected(f.error());
    ZipWriter writer;
    writer.output = std::move(*f);
    auto clock = std::time(nullptr);
    // WASI has no configured time zone. Avoid loading TZ from the environment.
    if (auto *d = std::gmtime(&clock); d && d->tm_year >= 80 && d->tm_year < 208) {
        writer.day = ((d->tm_year - 80) << 9) | ((d->tm_mon + 1) << 5) | d->tm_mday;
        writer.time = (d->tm_hour << 11) | (d->tm_min << 5) | (d->tm_sec / 2);
    }
    extracting = true;
    auto r = co_await pack_selection(active, writer);
    auto closed = writer.output.close();
    if (r && !closed)
        r = closed;
    if (r && p.root) {
        auto staged = co_await stage(active, name);
        auto src = co_await ctx->fs().open("archive.tmp");
        if (!staged)
            r = std::unexpected(staged.error());
        else if (!src)
            r = std::unexpected(src.error());
        else {
            r = co_await stream(*src, staged->handle(), writer.position);
            if (r && cancelled)
                r = std::unexpected(Error::cancelled);
            if (r)
                r = publish(staged->handle(), writer.position);
        }
    } else if (r)
        r = co_await ctx->fs().rename("archive.tmp", to);
    extracting = false;
    if (p.root || !r)
        (void)co_await ctx->fs().remove("archive.tmp");
    if (!r)
        co_return r;
    if (auto refresh_src = co_await scan(active); !refresh_src)
        co_return refresh_src;
    if (!panes[1 - active].archive)
        if (auto other = co_await scan(1 - active); !other)
            co_return other;
    status = "已创建 " + name;
    co_return Result<void>{};
}
