// Included in Manager so the rendering code shares the pane and gesture geometry.
static Icon action_icon(Action a) {
    switch (a) {
    case Action::exit_app:
        return Icon::exit_app;
    case Action::lan:
        return Icon::sync;
    case Action::storage:
        return Icon::storage;
    case Action::local:
    case Action::folder:
        return Icon::folder;
    case Action::file:
        return Icon::file;
    case Action::edit_text:
    case Action::rename:
        return Icon::rename;
    case Action::remove:
        return Icon::trash;
    case Action::pack:
        return Icon::archive;
    case Action::external_view:
    case Action::open_as:
    case Action::open_default:
        return Icon::open_as;
    case Action::open_text:
        return Icon::file;
    case Action::open_hex:
        return Icon::binary;
    case Action::bookmark:
    case Action::bookmarks:
    case Action::go_bookmark:
        return Icon::bookmark;
    case Action::unpack_package:
    case Action::extract_zip:
    case Action::extract_all:
    case Action::extract:
        return Icon::unpack;
    case Action::copy:
        return Icon::copy;
    case Action::move:
        return Icon::move;
    case Action::order_menu:
    case Action::set_order:
        return Icon::sort;
    case Action::search:
    case Action::filter:
        return Icon::search;
    case Action::refresh:
        return Icon::reload;
    default:
        return Icon::info;
    }
}
std::string name_line(std::string_view name, int available) const {
    // The role fonts are proportional. Reserve extra space for wide glyphs
    // and stop on a UTF-8 boundary before passing a line to the Host.
    size_t i = 0, prefix = 0;
    int used = 0;
    while (i < name.size()) {
        unsigned b = uint8_t(name[i]);
        unsigned n = b < 128 ? 1 : b < 224 ? 2 : b < 240 ? 3 : 4;
        int width = 17;
        if (n == 1) {
            constexpr std::string_view narrow = "ilI.,:;!| ";
            constexpr std::string_view wide = "MW@%";
            width = narrow.find(char(b)) != narrow.npos ? 5 : wide.find(char(b)) != wide.npos ? 15 : 10;
        }
        used += width;
        if (used > available)
            return std::string(name.substr(0, prefix)) + "…";
        i += n;
        if (used <= available - 16)
            prefix = i;
    }
    return std::string(name);
}
std::string path_line(std::string_view path, int available) const {
    auto line = name_line(path, available);
    if (line == path)
        return line;
    size_t start = path.starts_with('/') ? 1 : 0;
    for (auto slash = path.find('/', start); slash != path.npos && slash + 1 < path.size();
         slash = path.find('/', slash + 1)) {
        auto tail = "…/" + std::string(path.substr(slash + 1));
        line = name_line(tail, available);
        if (line == tail)
            break;
    }
    return line;
}
int popup_w() const { return std::min(panel ? 352 : 246, w - 16); }
int popup_x() const { return panel ? (w - popup_w()) / 2 : w - popup_w() - 6; }
int panel_head() const { return h < 300 ? 38 : 48; }
int menu_height() const {
    return panel ? panel_head() + ((int(choices.size()) + 1) / 2) * choice_h() + 6
                 : int(choices.size()) * choice_h();
}
int menu_y() const { return panel ? (h - menu_height()) / 2 : std::min(51, h - menu_height() - 8); }
int menu_hit(int x, int y) const {
    int dx = x - popup_x(), dy = y - menu_y() - (panel ? panel_head() : 0);
    if (dx < 0 || dx >= popup_w() || dy < 0)
        return -1;
    int idx = panel ? (dy / choice_h()) * 2 + (dx >= popup_w() / 2) : dy / choice_h();
    return idx < int(choices.size()) ? idx : -1;
}
// Fit against the source pixel dimensions, even when the Host decoded a smaller asset.
// A small picture occupies at most its native physical pixel size at any display density.
void draw_image(Commands &c, CanvasRegion area, const Asset &asset) {
    const auto &d = asset.descriptor();
    const int sw = d.source_width, sh = d.source_height;
    if (!sw || !sh || area.width < 1 || area.height < 1)
        return;
    const auto density = env.display().get().density_q16;
    const int native_w = std::max(1, int(int64_t(sw) * 65536 / (density ? density : 65536)));
    const int native_h = std::max(1, int(int64_t(sh) * 65536 / (density ? density : 65536)));
    int width = std::min(area.width, native_w), height = std::min(area.height, native_h);
    if (int64_t(width) * sh > int64_t(height) * sw)
        width = std::max(1, int((int64_t(height) * sw + sh / 2) / sh));
    else
        height = std::max(1, int((int64_t(width) * sh + sw / 2) / sw));
    c.image({area.x + (area.width - width) / 2, area.y + (area.height - height) / 2, width, height}, asset,
            ImageFit::contain);
}
bool scrollbar_visible(const Pane &p, uint64_t time) const {
    return p.scroll.maximum > 0 && (p.scroll.dragging || (p.scroll.moved_at && time - p.scroll.moved_at < 220));
}
CanvasRegion pane_bounds(int s) const {
    int left = s ? w / 2 + 3 : 0;
    return {x0 + left, y0 + list_top, s ? w - left : w / 2 - 2, bottom() - list_top};
}
void pane_draw(int s) {
    auto batches = std::span<Commands, 2>(frame_commands.data() + 1 + 2 * s, 2);
    for (auto &c : batches)
        c.reset();
    auto clip = pane_bounds(s);
    int x = clip.x, pw = clip.width;
    auto &p = panes[s];
    bool paged = p.more || p.page;
    p.scroll.layout(list_top, bottom(), row_h, 1 + p.rows.size() + paged);
    auto *c = &batches[0];
    int side = std::clamp(row_h - 10, 24, 34);
    int tx = x + 6 + side + 5, tw = pw - (tx - x) - 4;
    if (p.label_width != tw) {
        p.labels.clear();
        p.label_width = tw;
    }
    p.labels.resize(p.rows.size());
    c->clip(clip);
    int total = 1 + int(p.rows.size()) + paged;
    for (int row = p.scroll.first(); row < total && p.scroll.y(row) < bottom(); ++row) {
        if (c == &batches[0] && c->bytes_used() > 3300) {
            c->pop_clip();
            c = &batches[1];
            c->clip(clip);
        }
        int y = y0 + p.scroll.y(row);
        if (row > int(p.rows.size())) {
            if (p.page)
                icon(*c, Icon::back, x + (p.more ? pw / 4 : pw / 2), y + row_h / 2, teal);
            if (p.more)
                icon(*c, Icon::forward, x + (p.page ? 3 * pw / 4 : pw / 2), y + row_h / 2, teal);
            continue;
        }
        auto item = row ? &p.rows[row - 1] : nullptr;
        auto kind = item ? item->kind : Kind::folder;
        bool picked = item && item->selected;
        if (picked || (item && p.focus == row - 1))
            c->rect(x, y, pw, row_h, mint);
        if (item && p.focus == row - 1)
            c->rect(x, y, 3, row_h, teal);
        int ix = x + 6, iy = y + (row_h - side) / 2;
        if (const auto *thumb =
                (kind == Kind::image || kind == Kind::package) ? visible_thumbnail(s, row - 1) : nullptr)
            draw_image(*c, {ix, iy, side, side}, *thumb);
        else {
            constexpr Icon file_icons[] = {Icon::folder,  Icon::image, Icon::package, Icon::file,
                                           Icon::archive, Icon::audio, Icon::video,   Icon::binary};
            c->rect(ix, iy, side, side, kind == Kind::folder ? 0x292929ff : styles[int(kind)].tint, 5);
            icon(*c, file_icons[int(kind)], ix + side / 2, iy + side / 2, white);
        }
        if (picked) {
            c->circle(ix + side - 3, iy + side - 4, 7, teal);
            c->line(ix + side - 7, iy + side - 4, ix + side - 4, iy + side - 1, white, 2);
            c->line(ix + side - 4, iy + side - 1, ix + side, iy + side - 7, white, 2);
        }
        if (!item) {
            label(*c, tx, y, tw, row_h, ink, "..");
            continue;
        }
        auto &cached = p.labels[row - 1];
        if (cached.name.empty()) {
            cached.name = name_line(item->entry.name(), tw);
            cached.detail = kind == Kind::folder ? "文件夹" : size_text(item->entry.info.size);
        }
        c->clip({tx, y + 2, tw, row_h / 2 + 3});
        label(*c, tx, y + 3, tw + 64, row_h / 2 + 2, ink, cached.name, 1);
        c->pop_clip();
        label(*c, tx, y + row_h / 2 + 1, tw, row_h / 2 - 3, dim, cached.detail, 0);
    }
    c->pop_clip();
    p.bar_drawn = scrollbar_visible(p, now());
    if (p.bar_drawn) {
        c->rect(x + pw - 3, y0 + p.scroll.thumb_y(), 2, p.scroll.thumb_size(), 0xa2a2a2ff, 1);
    }
}
void browser_header(Commands &c) {
    auto &p = panes[active];
    auto sel = selected();
    c.rect(x0, y0, w, list_top, bar);
    icon(c, Icon::menu, x0 + 22, y0 + list_top / 2, white);
    icon(c, Icon::more, x0 + w - 22, y0 + list_top / 2, white);
    bool pager = header_pager();
    int text_width = w - 90 - (pager ? 72 : 0);
    if (pager) {
        icon(c, Icon::back, x0 + w - 100, y0 + list_top / 2, p.page ? white : dim);
        icon(c, Icon::forward, x0 + w - 64, y0 + list_top / 2, p.more ? white : dim);
    }
    std::string path = "/" + p.location();
    if (!path.ends_with('/'))
        path += "/";
    c.clip({x0 + 44, y0, text_width, list_top - 2});
    std::string heading;
    if (pager && text_width < 120) {
        path.pop_back();
        heading = name_line(std::string_view(path).substr(path.rfind('/') + 1), text_width);
    } else {
        heading = path_line(path, text_width);
    }
    label(c, x0 + 44, y0 + 2, text_width + 60, 29, white, heading, 2);
    unsigned folders =
        std::count_if(p.rows.begin(), p.rows.end(), [](const Item &i) { return i.kind == Kind::folder; });
    std::string summary = busy ? (status.empty() ? "处理中…" : status) : status;
    if (summary.empty() && !sel.empty())
        summary = "已选 " + std::to_string(sel.size()) + " 项";
    if (summary.empty() && !p.filter.empty())
        summary = "筛选  " + p.filter;
    if (summary.empty()) {
        summary = "文件夹 " + std::to_string(folders) + "   文件 " + std::to_string(p.rows.size() - folders);
        if (p.page || p.more) {
            auto page = "第 " + std::to_string(p.page + 1) + " 页";
            summary = text_width < 120 ? page : page + "   " + summary;
        }
    }
    label(c, x0 + 45, y0 + 30, text_width + 60, 19, 0xc9c9c9ff, clipped(summary, 100), 0);
    c.pop_clip();
    c.rect(x0 + (active ? w / 2 : 0), y0 + list_top - 2, w / 2, 2, 0x89b6ddff);
    c.rect(x0, y0 + bottom(), w, 1, edge);
    const auto &hist = history[active];
    constexpr Icon normal[] = {Icon::back, Icon::forward, Icon::plus, Icon::sync, Icon::up};
    constexpr Icon multi[] = {Icon::all, Icon::invert, Icon::similar, Icon::copy, Icon::more};
    for (int i = 0; i < 5; ++i) {
        bool off = sel.empty() && ((i == 0 && !p.archive && hist.index == 0) ||
                                   (i == 1 && (p.archive || hist.index + 1 >= hist.visits.size())) ||
                                   (i == 2 && (p.archive || !p.writable)));
        icon(c,
             sel.empty()           ? normal[i]
             : i == 3 && p.archive ? Icon::unpack
                                   : multi[i],
             x0 + (2 * i + 1) * w / 10, y0 + h - 22, off ? 0xc8c8c8ff : 0x606060ff);
    }
}
void draw() {
    if (!visible || !canvas.mounted())
        return;
    auto metrics = env.display().get();
    const PixelRect display_bounds{0, 0, int(metrics.width), int(metrics.height)};
    const auto surface = surface_to_canvas_region(display_bounds, metrics);
    // Round panels need an inscribed rectangle for the toolbar hit targets.
    const auto viewport =
        metrics.shape == 2 ? surface_to_canvas_region(safe_rectangle(metrics), metrics) : surface;
    x0 = viewport.x;
    y0 = viewport.y;
    w = viewport.width;
    h = viewport.height;
    if (w < 130 || h < 145)
        return;
    row_h = std::max(w >= 360 ? 46 : 40, (bottom() - list_top + 12) / 13);
    auto &cmds = frame_commands;
    if (!full_redraw && pane_damage && screen == Screen::list) {
        std::array<CanvasRegion, 2> changed;
        size_t count = 0;
        for (int s = 0; s < 2; ++s) {
            if (pane_damage & (1u << s)) {
                pane_draw(s);
                changed[count++] = pane_bounds(s);
            }
        }
        full_redraw = !canvas.present(std::span<Commands>(cmds), std::span(changed).first(count));
        pane_damage = 0;
        dirty = false;
        return;
    }
    for (auto &batch : cmds)
        batch.reset();
    auto &c = cmds[0];
    c.rect(0, 0, surface.width, surface.height, paper);
    if (y0 > 0)
        c.rect(0, 0, surface.width, y0 + (screen == Screen::preview || screen == Screen::edit ? 44 : list_top),
               bar);
    if (screen == Screen::list || screen == Screen::menu || screen == Screen::confirm || screen == Screen::drawer) {
        browser_header(c);
        const int center = x0 + w / 2, direction = active ? -1 : 1;
        c.rect(center, y0 + list_top, 1, bottom() - list_top, 0xa4a4a4ff);
        c.rect(center + direction, y0 + list_top, 1, bottom() - list_top, 0xcdcdcdff);
        c.rect(center + 2 * direction, y0 + list_top, 1, bottom() - list_top, 0xe7e7e7ff);
        pane_draw(0);
        pane_draw(1);
        auto &overlay = cmds.back();
        if (screen == Screen::drawer)
            draw_drawer(overlay);
        else if (screen == Screen::menu) {
            int x = x0 + popup_x(), y = y0 + menu_y(), mw = popup_w(), mh = menu_height(),
                head = panel ? panel_head() : 0;
            if (panel)
                overlay.rect(x0, y0, w, h, 0x00000031);
            overlay.rect(x + 1, y + 2, mw, mh, 0x00000035, 4);
            overlay.rect(x, y, mw, mh, white, 4, 1, edge);
            if (panel) {
                auto sel = selected();
                auto &item = panes[active].rows[sel.front()];
                std::string heading =
                    sel.size() == 1 ? item.entry.bytes : "已选 " + std::to_string(sel.size()) + " 项";
                label(overlay, x + 16, y, mw - 60, head, ink, name_line(heading, mw - 60), 2);
                icon(overlay, Icon::cancel, x + mw - 20, y + head / 2, dim);
                overlay.rect(x + 1, y + head - 1, mw - 2, 1, edge);
            }
            for (size_t i = 0; i < choices.size(); ++i) {
                int cx = x + (panel ? (i % 2) * (mw / 2) : 0);
                int cy = y + head + (panel ? i / 2 : i) * choice_h();
                auto op = choices[i].first;
                auto color = op == Action::remove ? 0xb44741ff : ink;
                const bool bookmark_row = op == Action::go_bookmark;
                Icon glyph = bookmark_row ? (bookmarks[bookmark_slots[i]]->folder ? Icon::folder : Icon::file)
                                          : action_icon(op);
                if (op == Action::set_order && i == unsigned(panes[active].order))
                    glyph = Icon::check;
                icon(overlay, glyph, cx + (panel ? 19 : 21), cy + choice_h() / 2, color);
                int offset = panel ? 37 : 42;
                int avail = (panel ? mw / 2 : mw) - offset - 3;
                if (bookmark_row) {
                    avail -= 34;
                    icon(overlay, Icon::cancel, cx + mw - 17, cy + choice_h() / 2, dim);
                }
                label(overlay, cx + offset, cy, avail, choice_h(), color,
                      panel ? choices[i].second : name_line(choices[i].second, avail),
                      w < 300 && panel ? 0 : 1);
            }
        } else if (screen == Screen::confirm) {
            overlay.rect(x0, y0, w, h, 0x00000066);
            int cw = std::min(328, w - 20), ch = 144;
            int x = x0 + (w - cw) / 2, y = y0 + (h - ch) / 2;
            overlay.rect(x, y, cw, ch, white, 5);
            std::string op = confirm_action == Action::remove ? "删除"
                             : confirm_action == Action::extract || (confirm_action == Action::extract_all ||
                                                                     confirm_action == Action::extract_zip)
                                 ? "解压"
                             : confirm_action == Action::move ? "移动"
                                                              : "复制";
            label(overlay, x + 16, y + 9, cw - 32, 35, ink,
                  confirm_action == Action::external_default ? "导出副本并用外部应用打开？"
                  : confirm_action == Action::external_view ? "导出副本并选择打开应用？"
                  : (confirm_action == Action::extract_all || confirm_action == Action::extract_zip)
                      ? "解压整个压缩包？"
                      : op + "选中的 " + std::to_string(selected().size()) + " 项？",
                  2);
            std::string target =
                (confirm_action == Action::external_view || confirm_action == Action::external_default) &&
                        (!panes[1 - active].root || !panes[1 - active].writable || panes[1 - active].archive)
                    ? "下一步选择保存目录"
                : confirm_action == Action::remove ? "文件夹中的内容也会删除"
                                                   : "目标  /" + panes[1 - active].location();
            label(overlay, x + 16, y + 48, cw - 32, 41, dim, clipped(target, 100));
            overlay.rect(x + 1, y + ch - 45, cw - 2, 1, edge);
            icon(overlay, Icon::cancel, x + cw / 4, y + ch - 22, dim);
            icon(overlay, confirm_action == Action::remove ? Icon::trash : Icon::check, x + cw * 3 / 4,
                 y + ch - 22, confirm_action == Action::remove ? 0xb94141ff : teal);
        }
    } else if (screen == Screen::share_choice) {
        c.rect(x0, y0, w, 44, bar);
        icon(c, Icon::back, x0 + 21, y0 + 22, white);
        label(c, x0 + 44, y0, w - 54, 44, white, "局域网传输", 2);
        for (int i = 0; i < 2; ++i) {
            int top = y0 + 50 + 50 * i;
            icon(c, i ? Icon::storage : Icon::folder, x0 + 23, top + 23, teal);
            label(c, x0 + 44, top, w - 52, 25, ink, i ? "共享设备目录" : "管理 PT 文件空间");
            auto &pane = panes[active];
            auto sub = pane.root || pane.archive ? std::string{} : pane.path;
            label(c, x0 + 44, top + 24, w - 52, 23, dim,
                  i ? "选择目录 · 浏览和收发文件" : name_line("管理 /" + sub, w - 52), 0);
        }
    } else if (screen == Screen::transfer) {
        draw_transfer();
    } else if (screen == Screen::document || screen == Screen::discard || screen == Screen::save_confirm) {
        draw_document(c);
    } else if (screen == Screen::results) {
        c.rect(x0, y0, w, list_top, bar);
        icon(c, search_running ? Icon::cancel : Icon::back, x0 + 22, y0 + list_top / 2, white);
        label(c, x0 + 44, y0 + 2, w - 52, 28, white, name_line(query, w - 52), 2);
        std::string count = search_running ? "搜索中  " : "找到 ";
        count += std::to_string(hits.size()) + " 项";
        if (!hits.empty() && !search_running && search_note.empty())
            count += " · 点结果定位";
        label(c, x0 + 44, y0 + 30, w - 52, 18, 0xc9c9c9ff, count, 0);
        int rows = result_rows();
        result_page = std::min(result_page, unsigned(result_pages() - 1));
        for (int n = 0; n < rows; ++n) {
            size_t i = result_page * rows + n;
            if (i >= hits.size())
                break;
            const auto &hit = hits[i];
            auto path = std::string_view(hit.path);
            auto slash = path.rfind('/');
            auto leaf = path.substr(slash + 1);
            auto &body = cmds[1 + n / 8 % 4];
            int y = y0 + list_top + n * row_h;
            icon(body, hit.kind == Kind::folder ? Icon::folder : Icon::file, x0 + 20, y + row_h / 2,
                 styles[int(hit.kind)].tint);
            label(body, x0 + 38, y + 1, w - 45, row_h / 2 + 3, ink, name_line(leaf, w - 45));
            std::string dir = slash == path.npos ? "/" : "/" + std::string(path.substr(0, slash));
            label(body, x0 + 38, y + row_h / 2 + 1, w - 45, row_h / 2 - 2, dim, path_line(dir, w - 45), 0);
        }
        if (hits.empty() && !search_running)
            label(c, x0 + 8, y0 + list_top, w - 16, std::max(20, bottom() - list_top), dim,
                  search_note.empty() ? "没有匹配的文件或文件夹" : search_note, 1, 1);
        c.rect(x0, y0 + bottom(), w, 1, edge);
        if (result_pages() > 1) {
            icon(c, Icon::back, x0 + 23, y0 + h - 22, result_page ? ink : edge);
            icon(c, Icon::forward, x0 + w - 23, y0 + h - 22,
                 int(result_page) + 1 < result_pages() ? ink : edge);
        }
        auto footer = search_note.empty()
                          ? std::to_string(result_page + 1) + " / " + std::to_string(result_pages())
                          : search_note;
        if (result_pages() > 1 || (!search_note.empty() && !hits.empty()))
            label(c, x0 + 35, y0 + bottom(), w - 70, 44, dim, footer, 0, 1);
    } else {
        c.rect(x0, y0, w, 44, bar);
        icon(c, Icon::back, x0 + 22, y0 + 22, white);
        auto heading = screen == Screen::preview       ? title
                       : edit_action == Action::jump_page ? "跳转到页"
                       : edit_action == Action::find_text ? "查找文字"
                       : edit_action == Action::pack   ? "压缩为 ZIP"
                       : edit_action == Action::folder ? "新建文件夹"
                       : edit_action == Action::rename ? "重命名"
                       : edit_action == Action::search ? "搜索子目录"
                       : edit_action == Action::filter ? "筛选文件名"
                                                       : "新建文件";
        bool pencil =
            screen == Screen::preview && !showing_info &&
            (viewer == Action::open_text || panes[preview_side].rows[preview_index].kind == Kind::text);
        int heading_width = w - (pencil ? 133 : 90);
        label(c, x0 + 45, y0, heading_width, 44, white, name_line(heading, heading_width), 1);
        if (pencil)
            icon(c, Icon::rename, x0 + w - 65, y0 + 22, white);
        if (screen == Screen::preview && !showing_info)
            icon(c, Icon::info, x0 + w - 22, y0 + 22, white);
        if (screen == Screen::edit) {
            icon(c, Icon::check, x0 + w - 22, y0 + 22, white);
            sync_editor();
            c.rect(x0 + 14, y0 + 92, w - 28, 1, teal);
            label(c, x0 + 14, y0 + 99, w - 28, 30, dim,
                  edit_action == Action::jump_page ? "输入目标页码"
                  : edit_action == Action::find_text ? "再次确认同一关键词可查找下一处"
                  : edit_action == Action::search   ? "输入要查找的文件或文件夹名称"
                  : edit_action == Action::filter ? "留空可显示全部文件"
                                                  : "输入名称后确认",
                  0);
        } else {
            label(c, x0 + 12, y0 + 46, w - 24, 24, dim, detail, 0);
            if (picture && lines.empty())
                draw_image(c, {x0 + 3, y0 + 72, w - 6, h - 75}, *picture);
            else {
                if (picture)
                    draw_image(c, {x0 + 12, y0 + 70, 48, 48}, *picture);
                auto &body = cmds[1];
                for (int n = 0; n < preview_rows() && n + line_offset < int(lines.size()); ++n)
                    label(body, x0 + 12, y0 + preview_start() + 21 * n, w - 24, 21, ink, lines[n + line_offset],
                          1);
                if (lines.empty())
                    label(c, x0 + 12, y0 + 80, w - 24, h - 100, dim, busy ? "正在读取…" : status, 1, 1);
                if (preview_can_scroll()) {
                    if (text_preview && preview_pages() > 1)
                        label(c, x0 + w / 3, y0 + h - 32, w / 3, 32, dim,
                              std::to_string(preview_page + 1) + " / " + std::to_string(preview_pages()), 0, 1);
                    icon(c, Icon::back, x0 + w / 4, y0 + h - 16, dim);
                    icon(c, Icon::forward, x0 + 3 * w / 4, y0 + h - 16, dim);
                }
            }
        }
    }
    full_redraw = !canvas.present(std::span<Commands>(cmds));
    pane_damage = 0;
    dirty = false;
}
