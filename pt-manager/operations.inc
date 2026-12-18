// SPDX-License-Identifier: MIT
// Clipboard entries own their names and location. No pane indices or open
// directory cursors survive navigation.
struct Clipboard {
    Location source{};
    std::vector<DirectoryEntry> entries;
    bool cut = false;
};
Clipboard clipboard;
Clipboard snapshot(bool cut) const {
    Clipboard out{location(active), {}, cut};
    for (int i : selected())
        out.entries.push_back(panes[active].rows[i].entry);
    return out;
}
std::string clip_label() const {
    return (clipboard.cut ? "已剪切 " : "已复制 ") + std::to_string(clipboard.entries.size()) + " 项 · ＋粘贴";
}
void remember_selection(bool cut) {
    if (panes[active].archive || (cut && !panes[active].mutations))
        return;
    clipboard = snapshot(cut);
    for (auto &row : panes[active].rows)
        row.selected = false;
    status = clip_label();
    refresh();
}
void release_cursors() {
    for (auto &p : panes) {
        p.cursor.close();
        p.cursor_root.close();
    }
}
struct Parent {
    File owner;
    uint64_t handle{};
    std::string_view name;
};
Task<Parent> parent_of(Directory &root, std::string_view path) {
    Parent result{};
    auto slash = path.rfind('/');
    if (slash != path.npos) {
        auto dir = co_await root.open(path.substr(0, slash), dir_mode);
        if (!dir)
            co_return std::unexpected(dir.error());
        result.owner = std::move(*dir);
        path.remove_prefix(slash + 1);
    }
    result.handle = result.owner ? result.owner.handle() : root.handle();
    result.name = path;
    co_return result;
}
Task<void> mutate(uint16_t op, Directory &root, std::string path,
                  Directory *target = nullptr, std::string to = {}) {
    if (!root) {
        auto src = private_path(path);
        if (op == PXA_FS_REMOVE_AT)
            co_return co_await ctx->fs().remove(src);
        if (op == PXA_FS_MKDIR_AT)
            co_return co_await ctx->fs().make_directory(src);
        if (op == PXA_FS_RENAME_AT && target && !*target) {
            if (auto found = co_await ctx->fs().stat(private_path(to)); found)
                co_return std::unexpected(Error::busy);
            else if (found.error() != Error::not_found)
                co_return std::unexpected(found.error());
            co_return co_await ctx->fs().rename(src, private_path(to));
        }
        co_return std::unexpected(Error::unsupported);
    }
    auto a = co_await parent_of(root, path);
    if (!a)
        co_return std::unexpected(a.error());
    const size_t prefix = target ? 20 : 10;
    Bytes packet(prefix + a->name.size());
    wire::put64(packet.data(), a->handle);
    wire::put16(packet.data() + (target ? 16 : 8), a->name.size());
    memcpy(packet.data() + prefix, a->name.data(), a->name.size());
    Parent dest{};
    if (target) {
        auto b = co_await parent_of(*target, to);
        if (!b)
            co_return std::unexpected(b.error());
        dest = std::move(*b);
        packet.resize(prefix + a->name.size() + dest.name.size());
        wire::put64(packet.data() + 8, dest.handle);
        wire::put16(packet.data() + 18, dest.name.size());
        memcpy(packet.data() + prefix + a->name.size(), dest.name.data(), dest.name.size());
    }
    auto event = co_await ctx->request(5, op, packet, true);
    if (!event)
        co_return std::unexpected(event.error());
    auto result = wire::result_body(event->payload);
    if (!result)
        co_return std::unexpected(result.error());
    co_return Result<void>{};
}
Task<File> read_entry(Directory &root, const std::string &path, OpenMode mode) {
    return root ? root.open(path, mode) : ctx->fs().open(private_path(path), mode);
}
Task<void> copy_file(Directory &src, const std::string &from, Directory &dst,
                     const std::string &to, uint64_t size) {
    auto file = co_await read_entry(src, from, OpenMode::read);
    if (!file)
        co_return std::unexpected(file.error());
    if (dst) {
        auto dest = co_await stage_path(dst, to, OpenMode::staged_create);
        if (!dest)
            co_return std::unexpected(dest.error());
        if (auto ok = co_await stream(*file, dest->handle(), size); !ok)
            co_return ok;
        co_return publish(dest->handle(), size);
    }
    auto tmp = co_await ctx->fs().open("transfer.tmp", exclusive);
    if (!tmp)
        co_return std::unexpected(tmp.error());
    auto ok = co_await stream(*file, tmp->handle(), size);
    auto closed = tmp->close();
    if (ok && !closed)
        ok = closed;
    if (ok)
        ok = co_await ctx->fs().rename("transfer.tmp", private_path(to));
    if (!ok)
        (void)co_await ctx->fs().remove("transfer.tmp");
    co_return ok;
}
// Only one enumeration handle stays open regardless of depth. Keep offsets,
// not a copy of the subtree. Reopen a parent after returning from a child.
Task<void> walk_tree(Directory &src, std::string from, Directory *dst = nullptr, std::string to = {}) {
    struct Level { size_t from_len, to_len, seen; };
    std::vector<Level> levels;
    File cursor;
    size_t seen = 0;
    for (;;) {
        if (!cursor) {
            auto opened = co_await read_entry(src, from, dir_mode);
            if (!opened)
                co_return std::unexpected(opened.error());
            cursor = std::move(*opened);
            for (size_t i = 0; i < seen; ++i) {
                auto skipped = co_await cursor.next();
                if (!skipped || !*skipped)
                    co_return std::unexpected(skipped ? Error::io_error : skipped.error());
            }
        }
        auto row = co_await cursor.next();
        if (!row)
            co_return std::unexpected(row.error());
        if (!*row) {
            cursor.close();
            if (!dst) {
                if (auto ok = co_await mutate(PXA_FS_REMOVE_AT, src, from); !ok)
                    co_return ok;
            }
            if (levels.empty())
                break;
            auto parent = levels.back();
            levels.pop_back();
            from.resize(parent.from_len);
            to.resize(parent.to_len);
            seen = parent.seen;
            continue;
        }
        const auto &child = **row;
        auto a = join(from, child.name());
        auto b = dst ? join(to, child.name()) : std::string{};
        if (dst)
            ++seen;
        if (child.info.kind == FileKind::directory) {
            cursor.close();
            if (dst) {
                if (auto ok = co_await mutate(PXA_FS_MKDIR_AT, *dst, b); !ok)
                    co_return ok;
            }
            levels.push_back({from.size(), to.size(), seen});
            from = std::move(a);
            to = std::move(b);
            seen = 0;
        } else if (dst) {
            if (auto ok = co_await copy_file(src, a, *dst, b, child.info.size); !ok)
                co_return ok;
        } else {
            if (auto ok = co_await mutate(PXA_FS_REMOVE_AT, src, a); !ok)
                co_return ok;
        }
    }
    co_return Result<void>{};
}
Task<void> remove_entry(Directory &src, std::string path, bool folder) {
    return folder ? walk_tree(src, std::move(path)) : mutate(PXA_FS_REMOVE_AT, src, std::move(path));
}
Task<void> transfer_entry(Directory &src, const std::string &base, const DirectoryEntry &entry, Pane &dest, bool move) {
    auto &dst = dest.root;
    auto from = join(base, entry.name()), to = dest.child(entry.name());
    bool folder = entry.info.kind == FileKind::directory;
    if (dest.archive || !dest.writable || (folder && !dest.mutations))
        co_return std::unexpected(Error::denied);
    if (!src && !dst && (from == to || (folder && to.starts_with(from + "/"))))
        co_return std::unexpected(Error::invalid_argument);
    if (src && dst) {
        auto check = co_await mutate(PXA_FS_CHECK_COPY_AT, src, from, &dst, to);
        if (!check && (folder || check.error() != Error::unsupported))
            co_return check;
    }
    if (move && bool(src) == bool(dst)) {
        auto moved = co_await mutate(PXA_FS_RENAME_AT, src, from, &dst, to);
        if (moved || moved.error() != Error::unsupported)
            co_return moved;
    }
    if (!dst) {
        if (auto exists = co_await ctx->fs().stat(private_path(to)); exists)
            co_return std::unexpected(Error::busy);
        else if (exists.error() != Error::not_found)
            co_return std::unexpected(exists.error());
    }
    if (folder) {
        // Publish a complete tree with one no-replace rename. On failure only
        // remove the staging directory created by this operation.
        auto tmp = dest.child(".pt-copy-" + std::to_string(now()));
        if (src && dst) {
            if (auto check = co_await mutate(PXA_FS_CHECK_COPY_AT, src, from, &dst, tmp); !check)
                co_return check;
        }
        if (auto ok = co_await mutate(PXA_FS_MKDIR_AT, dst, tmp); !ok)
            co_return ok;
        auto ok = co_await walk_tree(src, from, &dst, tmp);
        if (ok)
            ok = co_await mutate(PXA_FS_RENAME_AT, dst, tmp, &dst, to);
        if (!ok) {
            (void)co_await walk_tree(dst, tmp);
            co_return ok;
        }
    } else if (auto ok = co_await copy_file(src, from, dst, to, entry.info.size); !ok)
        co_return ok;
    if (move)
        co_return co_await remove_entry(src, from, folder);
    co_return Result<void>{};
}
Task<void> copy_one(int s, const Item &item, bool move) {
    return transfer_entry(panes[s].root, panes[s].path, item.entry, panes[1 - s], move);
}
Task<void> batch(Action action) {
    const bool pasting = action == Action::paste;
    int d = pasting ? active : 1 - active;
    if (panes[active].archive || (action != Action::remove && panes[d].archive))
        co_return std::unexpected(Error::denied);
    Clipboard immediate;
    if (!pasting)
        immediate = snapshot(action == Action::move);
    auto &work = pasting ? clipboard : immediate;
    Directory src;
    if (work.source.grant != std::array<std::byte, 16>{}) {
        auto opened = co_await ctx->fs().open_grant(permission, work.source.grant);
        if (!opened)
            co_return std::unexpected(opened.error());
        src = std::move(*opened);
    }
    release_cursors();
    unsigned done = 0;
    std::string message;
    for (const auto &entry : work.entries) {
        auto result = action == Action::remove
            ? co_await remove_entry(src, join(work.source.path, entry.name()), entry.info.kind == FileKind::directory)
            : co_await transfer_entry(src, work.source.path, entry, panes[d], work.cut);
        if (!result) {
            message = clipped(entry.name(), 30) + " · " + explain(result.error());
            break;
        }
        ++done;
    }
    src.close();
    if (pasting && work.cut)
        work.entries.erase(work.entries.begin(), work.entries.begin() + done);
    auto a = co_await scan(active);
    auto b = co_await scan(1 - active);
    status = message.empty() ? "已完成 " + std::to_string(done) + " 项"
                             : std::to_string(done) + " 项完成 · " + message;
    if (!a)
        co_return a;
    co_return b;
}
