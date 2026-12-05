// Included in Manager. Properties are loaded only when requested.
Task<void> directory_info(int s, const Item &item) {
    auto &p = panes[s];
    unsigned folders = 0, files = 0;
    uint64_t bytes = 0;
    if (p.archive) {
        std::string prefix = join(p.archive->inside, item.entry.name()) + "/";
        for (auto it = p.archive->entries.lower_bound(prefix);
             it != p.archive->entries.end() && it->first.starts_with(prefix); ++it) {
            if (it->second.directory)
                ++folders;
            else {
                ++files;
                bytes += it->second.size;
            }
        }
    } else {
        auto base = p.child(item.entry.name());
        auto f = co_await open(s, base, dir_mode);
        if (!f)
            co_return std::unexpected(f.error());
        std::vector<Walk> stack;
        stack.push_back({base, std::move(*f)});
        while (!stack.empty()) {
            auto &frame = stack.back();
            auto e = co_await frame.directory.next();
            if (!e)
                co_return std::unexpected(e.error());
            if (!*e) {
                stack.pop_back();
                continue;
            }
            const auto &v = **e;
            if (v.info.kind == FileKind::directory) {
                auto path = join(frame.relative, v.name());
                auto child = co_await open(s, path, dir_mode);
                if (!child)
                    co_return std::unexpected(child.error());
                stack.push_back({std::move(path), std::move(*child)});
                ++folders;
            } else {
                ++files;
                bytes += v.info.size;
            }
        }
    }
    wrap("包含  " + std::to_string(folders) + " 个文件夹，" + std::to_string(files) + " 个文件");
    wrap("内容大小  " + size_text(bytes) + "（" + std::to_string(bytes) + " 字节）");
    co_return Result<void>{};
}
Task<void> properties(int s, const Item &item) {
    auto &p = panes[s];
    auto size = item.entry.info.size;
    detail = std::string(styles[int(item.kind)].label) + "属性";
    wrap("名称  " + item.entry.bytes);
    if (item.kind == Kind::image || item.kind == Kind::package) {
        auto file = co_await readable(s, item);
        if (!file)
            wrap(explain(file.error()));
        else if (item.kind == Kind::image) {
            auto info = co_await image_info(*file, size);
            wrap(info ? *info : explain(info.error()));
        } else {
            auto info = co_await read_package(*file, size, true);
            if (!info)
                wrap(explain(info.error()));
            else {
                if (!info->title.empty())
                    wrap("应用名  " + info->title);
                wrap("版本  " + info->version + "（发布序号 " + std::to_string(info->sequence) + "）");
                wrap("应用 ID  " + info->id);
                if (!info->min_sdk.empty())
                    wrap("SDK  最低 " + info->min_sdk + " / 目标 " + info->target_sdk);
                std::string targets;
                for (auto &t : info->targets) {
                    if (!targets.empty())
                        targets += "、";
                    targets += t;
                }
                wrap("目标架构  " + (targets.empty() ? "资源包" : targets));
                wrap("声明权限  " + (info->permissions.empty()
                                         ? std::string("无")
                                         : std::to_string(info->permissions.size()) + " 项"));
                for (auto &permission : info->permissions)
                    wrap(permission);
                wrap("包内文件  " + std::to_string(info->files) + " 个，展开后 " + size_text(info->unpacked));
                if (!info->description.empty())
                    wrap("说明  " + info->description);
            }
        }
    }
    if (item.kind == Kind::folder) {
        if (auto r = co_await directory_info(s, item); !r)
            wrap(explain(r.error()));
    } else
        wrap("文件大小  " + std::to_string(size) + " 字节（" + size_text(size) + "）");
    if (p.archive) {
        auto &e = p.archive->entries.find(join(p.archive->inside, item.entry.name()))->second;
        if (!e.directory) {
            wrap("压缩大小  " + std::to_string(e.packed) + " 字节");
            wrap("压缩方式  " + (e.method == 0   ? std::string("存储")
                                 : e.method == 8 ? std::string("Deflate")
                                                 : std::to_string(e.method)));
            char hex[12];
            snprintf(hex, sizeof(hex), "%08X", unsigned(e.crc));
            wrap(std::string("CRC32  ") + hex);
        }
        if (e.day) {
            char stamp[32];
            snprintf(stamp, sizeof(stamp), "%04u-%02u-%02u %02u:%02u:%02u", 1980u + (e.day >> 9),
                     unsigned((e.day >> 5) & 15), unsigned(e.day & 31), unsigned(e.time >> 11),
                     unsigned((e.time >> 5) & 63), unsigned((e.time & 31) * 2));
            wrap(std::string("包内修改时间  ") + stamp);
        }
    }
    auto path = p.location();
    if (!path.ends_with('/'))
        path += '/';
    wrap("位置  /" + path + item.entry.bytes);
    co_return Result<void>{};
}
