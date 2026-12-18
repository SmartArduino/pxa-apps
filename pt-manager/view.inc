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
    case Action::clear_clip:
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
    case Action::clip_copy:
    case Action::paste:
    case Action::copy:
        return Icon::copy;
    case Action::cut:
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
    case Action::sync:
        return Icon::sync;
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
int popup_w() const { return std::min(panel ? 388 : 276, w - 8); }
int popup_x() const { return panel ? (w - popup_w()) / 2 : w - popup_w() - 4; }
int panel_head() const { return panel ? header_h - 4 : 0; }
int menu_columns() const { return panel && popup_w() >= 244 ? 2 : 1; }
int choice_h() const { return h < 340 ? 27 : 38; }
int menu_rows() const { return (int(choices.size()) + menu_columns() - 1) / menu_columns(); }
int menu_limit() const { return (h - panel_head() - 8) / choice_h(); }
bool menu_scrolls() const { return menu_rows() > menu_limit(); }
int visible_choices() const { return std::min(menu_rows(), menu_limit() - int(menu_scrolls())); }
int menu_height() const { return panel_head() + (visible_choices() + int(menu_scrolls())) * choice_h(); }
int menu_y() const {
    return panel ? (h - menu_height()) / 2 : std::min(header_h, h - menu_height() - 4);
}
void scroll_menu(int delta) {
    menu_first = std::clamp(menu_first + delta, 0, menu_rows() - visible_choices());
    refresh();
}
void reveal_choice() {
    const int row = choice_focus / menu_columns();
    menu_first = std::clamp(menu_first, std::max(0, row - visible_choices() + 1),
                            std::min(row, menu_rows() - visible_choices()));
}
int menu_hit(int x, int y) const {
    int dx = x - popup_x(), dy = y - menu_y() - (panel ? panel_head() : 0);
    if (dx < 0 || dx >= popup_w() || dy < 0 || dy >= visible_choices() * choice_h())
        return -1;
    int idx = (menu_first + dy / choice_h()) * menu_columns() +
              (menu_columns() == 2 && dx >= popup_w() / 2);
    return idx < int(choices.size()) ? idx : -1;
}
void draw_focus(Commands &c, int x, int y, int width, int height) {
    c.rect(x, y, width, height, mint);
    c.rect(x, y, 2, height, teal);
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
    if (single_pane)
        return {x0, y0 + list_top, w, bottom() - list_top};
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
    const int first_item = parent_rows(p);
    layout_scroll(p);
    if (s == active && key_navigation && p.focus < 0 && !p.rows.empty())
        p.focus = std::clamp(p.scroll.first() - first_item, 0, int(p.rows.size()) - 1);
    auto *c = &batches[0];
    const bool inline_detail = pw >= 200;
    const bool two_lines = row_h >= 40 && !inline_detail;
    const int side = std::clamp(row_h - 6, 18, 32);
    const int tx = x + 5 + side + 5, text_right = x + pw - 5;
    const int text_width = text_right - tx;
    if (p.label_width != text_width || p.label_inline_detail != inline_detail) {
        p.labels.clear();
        p.label_width = text_width;
        p.label_inline_detail = inline_detail;
    }
    p.labels.resize(p.rows.size());
    c->clip(clip);
    int total = pane_rows(p), end_items = first_item + int(p.rows.size());
    for (int row = p.scroll.first(); row < total && p.scroll.y(row) < bottom(); ++row) {
        if (c == &batches[0] && c->bytes_used() > 3300) {
            c->pop_clip();
            c = &batches[1];
            c->clip(clip);
        }
        int y = y0 + p.scroll.y(row);
        if (row >= end_items) {
            if (p.page)
                icon(*c, Icon::back, x + (p.more ? pw / 4 : pw / 2), y + row_h / 2, teal);
            if (p.more)
                icon(*c, Icon::forward, x + (p.page ? 3 * pw / 4 : pw / 2), y + row_h / 2, teal);
            continue;
        }
        int index = row - first_item;
        auto item = index >= 0 ? &p.rows[index] : nullptr;
        auto kind = item ? item->kind : Kind::folder;
        const bool show_size = inline_detail && kind != Kind::folder;
        const int tw = text_width - (show_size ? 52 : 0);
        bool picked = item && item->selected;
        const bool focused = item && p.focus == index && (s == active || !key_navigation);
        if (picked || focused)
            c->rect(x, y, pw, row_h, mint);
        if (focused)
            c->rect(x, y, 3, row_h, teal);
        int ix = x + 5, iy = y + (row_h - side) / 2;
        if (const auto *thumb =
                (kind == Kind::image || kind == Kind::package) ? visible_thumbnail(s, index) : nullptr)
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
        auto &cached = p.labels[index];
        if (cached.name.empty()) {
            cached.name = name_line(item->entry.name(), tw);
            cached.detail = kind == Kind::folder ? "文件夹" : size_text(item->entry.info.size);
        }
        const int name_h = two_lines ? row_h / 2 + 2 : row_h;
        c->clip({tx, y, tw, name_h});
        label(*c, tx, y, tw + 48, name_h, ink, cached.name, 1);
        c->pop_clip();
        if (two_lines)
            label(*c, tx, y + row_h / 2 + 1, tw, row_h / 2 - 2, dim, cached.detail, 0);
        else if (show_size)
            label(*c, tx + tw + 4, y, 48, row_h, dim, cached.detail, 0, 2);
    }
    c->pop_clip();
    p.bar_drawn = scrollbar_visible(p, now());
    if (p.bar_drawn) {
        c->rect(x + pw - 3, y0 + p.scroll.thumb_y(), 2, p.scroll.thumb_size(), 0xa2a2a2ff, 1);
    }
}
int header_button_w() const { return w < 220 ? 31 : 40; }
void browser_header(Commands &c) {
    auto &p = panes[active];
    auto sel = selected();
    c.rect(x0, y0, w, list_top, bar);
    int button = header_button_w(), mid = y0 + header_h / 2;
    icon(c, Icon::menu, x0 + button / 2, mid, white);
    icon(c, Icon::more, x0 + w - button / 2, mid, white);
    bool pager = header_pager();
    int text_width = w - button * (pager ? 4 : 2) - 4;
    if (pager) {
        icon(c, Icon::back, x0 + w - 5 * button / 2, mid, p.page ? white : dim);
        icon(c, Icon::forward, x0 + w - 3 * button / 2, mid, p.more ? white : dim);
    }
    std::string path = "/" + p.location();
    if (!path.ends_with('/'))
        path += "/";
    c.clip({x0 + button + 2, y0, text_width, header_h});
    std::string heading;
    if (pager && text_width < 120) {
        path.pop_back();
        heading = name_line(std::string_view(path).substr(path.rfind('/') + 1), text_width);
    } else {
        heading = path_line(path, text_width);
    }
    label(c, x0 + button + 2, y0 + 1, text_width + 48, header_h - 17, white, heading, 1);
    unsigned folders =
        std::count_if(p.rows.begin(), p.rows.end(), [](const Item &i) { return i.kind == Kind::folder; });
    std::string summary = busy ? (status.empty() ? "处理中…" : status) : status;
    if (summary.empty() && !sel.empty())
        summary = "已选 " + std::to_string(sel.size()) + " 项";
    if (summary.empty() && !clipboard.entries.empty())
        summary = clip_label();
    if (summary.empty() && !p.filter.empty())
        summary = "筛选  " + p.filter;
    if (summary.empty()) {
        summary = "文件夹 " + std::to_string(folders) + "   文件 " + std::to_string(p.rows.size() - folders);
        if (p.page || p.more) {
            auto page = "第 " + std::to_string(p.page + 1) + " 页";
            summary = text_width < 120 ? page : page + "   " + summary;
        }
    }
    label(c, x0 + button + 2, y0 + header_h - 18, text_width + 48, 16, 0xc9c9c9ff, clipped(summary, 100), 0);
    c.pop_clip();
    if (single_pane) {
        for (int s = 0; s < 2; ++s) {
            int left = x0 + s * (w / 2), width = s ? w - w / 2 : w / 2;
            if (s == active)
                c.rect(left, y0 + header_h, width, list_top - header_h, teal);
            label(c, left, y0 + header_h, width, list_top - header_h, s == active ? white : 0xd0d0d0ff,
                  s ? "右窗格" : "左窗格", 0, 1);
        }
    } else
        c.rect(x0 + active * (w / 2), y0 + list_top - 2, w / 2, 2, 0x89b6ddff);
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
             x0 + (2 * i + 1) * w / 10, y0 + bottom() + footer_h / 2, off ? 0xc8c8c8ff : 0x606060ff);
    }
}
void draw() {
    if (!visible || !canvas.mounted())
        return;
    auto metrics = env.display().get();
    const PixelRect display_bounds{0, 0, int(metrics.width), int(metrics.height)};
    const auto surface = surface_to_canvas_region(display_bounds, metrics);
    const auto viewport = surface_to_canvas_region(safe_rectangle(metrics), metrics);
    const bool layout_changed = x0 != viewport.x || y0 != viewport.y || w != viewport.width || h != viewport.height;
    x0 = viewport.x;
    y0 = viewport.y;
    w = viewport.width;
    h = viewport.height;
    if (w < 130 || h < 130)
        return;
    single_pane = w < 248 || (w < 360 && h > w * 5 / 4);
    header_h = h < 230 ? 35 : h < 340 ? 37 : 47;
    footer_h = h < 230 ? 27 : h < 340 ? 32 : 42;
    list_top = header_h + (single_pane ? 22 : 0);
    row_h = std::max(h < 230 ? 24 : h < 340 ? 25 : (w >= 410 || single_pane ? 34 : 42),
                     (bottom() - list_top + 12) / 13);
    if (layout_changed) {
        full_redraw = true;
        capture.reset();
        press.reset();
        for (auto &p : panes)
            p.scroll.dragging = false;
        if (screen == Screen::menu) {
            if (key_navigation)
                reveal_choice();
            else
                menu_first = std::clamp(menu_first, 0, menu_rows() - visible_choices());
        }
        if (screen == Screen::results && result_focus >= 0)
            result_page = result_focus / result_rows();
        if (screen == Screen::preview)
            line_offset = std::min(line_offset, std::max(0, int(lines.size()) - preview_rows()));
    }
    auto &cmds = frame_commands;
    if (!full_redraw && pane_damage && screen == Screen::list) {
        std::array<CanvasRegion, 2> changed;
        size_t count = 0;
        for (int s = 0; s < 2; ++s) {
            if (pane_visible(s) && (pane_damage & (1u << s))) {
                pane_draw(s);
                changed[count++] = pane_bounds(s);
            }
        }
        if (count)
            full_redraw = !canvas.present(std::span<Commands>(cmds), std::span(changed).first(count));
        pane_damage = 0;
        dirty = false;
        return;
    }
    for (auto &batch : cmds)
        batch.reset();
    auto &c = cmds[0];
    c.rect(0, 0, surface.width, surface.height, paper);
    const bool browser = screen == Screen::list || screen == Screen::menu || screen == Screen::confirm ||
                         screen == Screen::drawer;
    const int top_bar = browser ? list_top : screen == Screen::results ? header_h : page_header();
    c.rect(0, 0, surface.width, y0 + top_bar, bar);
    if (browser) {
        browser_header(c);
        if (!single_pane) {
            const int center = x0 + w / 2, direction = active ? -1 : 1;
            c.rect(center, y0 + list_top, 1, bottom() - list_top, 0xa4a4a4ff);
            c.rect(center + direction, y0 + list_top, 1, bottom() - list_top, 0xcdcdcdff);
            c.rect(center + 2 * direction, y0 + list_top, 1, bottom() - list_top, 0xe7e7e7ff);
            pane_draw(1 - active);
        }
        pane_draw(active);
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
            int columns = menu_columns(), cell_w = mw / columns;
            int end = std::min(int(choices.size()), (menu_first + visible_choices()) * columns);
            for (int i = menu_first * columns; i < end; ++i) {
                int cx = x + (i % columns) * cell_w;
                int cy = y + head + (i / columns - menu_first) * choice_h();
                if (key_navigation && i == choice_focus)
                    draw_focus(overlay, cx + 1, cy, cell_w - 2, choice_h());
                auto op = choices[i].first;
                auto color = op == Action::remove ? 0xb44741ff : ink;
                const bool bookmark_row = op == Action::go_bookmark;
                Icon glyph = bookmark_row ? (bookmarks[bookmark_slots[i]]->folder ? Icon::folder : Icon::file)
                                          : action_icon(op);
                if (op == Action::set_order && i == int(panes[active].order))
                    glyph = Icon::check;
                icon(overlay, glyph, cx + (panel ? 19 : 21), cy + choice_h() / 2, color);
                int offset = panel ? 37 : 42;
                int avail = cell_w - offset - 3;
                if (bookmark_row) {
                    avail -= 34;
                    icon(overlay, Icon::cancel, cx + mw - 17, cy + choice_h() / 2, dim);
                }
                label(overlay, cx + offset, cy, avail, choice_h(), color,
                      name_line(choices[i].second, avail), cell_w < 150 ? 0 : 1);
            }
            if (menu_scrolls()) {
                int cy = y + mh - choice_h() / 2;
                overlay.rect(x + 1, y + mh - choice_h(), mw - 2, 1, edge);
                icon(overlay, Icon::back, x + mw / 4, cy, menu_first ? teal : edge);
                icon(overlay, Icon::forward, x + 3 * mw / 4, cy,
                     menu_first + visible_choices() < menu_rows() ? teal : edge);
            }
        } else if (screen == Screen::confirm) {
            overlay.rect(x0, y0, w, h, 0x00000066);
            const auto dialog = confirm_bounds();
            int cw = dialog.width, ch = dialog.height;
            int x = x0 + dialog.x, y = y0 + dialog.y;
            overlay.rect(x, y, cw, ch, white, 5);
            std::string op = confirm_action == Action::remove ? "删除"
                             : confirm_action == Action::extract || (confirm_action == Action::extract_all ||
                                                                     confirm_action == Action::extract_zip)
                                 ? "解压"
                             : confirm_action == Action::paste ? (clipboard.cut ? "移动" : "粘贴")
                             : confirm_action == Action::move ? "移动"
                                                              : "复制";
            label(overlay, x + 8, y + 6, cw - 16, 40, ink,
                  confirm_action == Action::external_default ? "导出副本并用外部应用打开？"
                  : confirm_action == Action::external_view ? "导出副本并选择打开应用？"
                  : (confirm_action == Action::extract_all || confirm_action == Action::extract_zip)
                      ? "解压整个压缩包？"
                  : confirm_action == Action::paste ? op + "剪贴板中的 " + std::to_string(clipboard.entries.size()) + " 项？"
                      : op + "选中的 " + std::to_string(selected().size()) + " 项？",
                  w < 225 ? 1 : 2);
            std::string target =
                (confirm_action == Action::external_view || confirm_action == Action::external_default) &&
                        (!panes[1 - active].root || !panes[1 - active].writable || panes[1 - active].archive)
                    ? "下一步选择保存目录"
                : confirm_action == Action::remove ? "文件夹中的内容也会删除"
                                                   : "目标  /" + panes[confirm_action == Action::paste ? active : 1 - active].location();
            label(overlay, x + 8, y + 47, cw - 16, ch - confirm_footer() - 47, dim, clipped(target, 100), 0);
            if (key_navigation)
                draw_focus(overlay, x + 1 + choice_focus * (cw / 2), y + ch - confirm_footer(),
                           cw / 2 - 2, confirm_footer());
            overlay.rect(x + 1, y + ch - confirm_footer(), cw - 2, 1, edge);
            icon(overlay, Icon::cancel, x + cw / 4, y + ch - confirm_footer() / 2, dim);
            icon(overlay, confirm_action == Action::remove ? Icon::trash : Icon::check, x + cw * 3 / 4,
                 y + ch - confirm_footer() / 2, confirm_action == Action::remove ? 0xb94141ff : teal);
        }
    } else if (screen == Screen::share_choice) {
        icon(c, Icon::back, x0 + 20, y0 + page_header() / 2, white);
        label(c, x0 + 40, y0, w - 48, page_header(), white, "局域网传输", 1);
        for (int i = 0; i < 2; ++i) {
            int row = share_row(), top = y0 + page_header() + row * i;
            if (key_navigation && choice_focus == i)
                draw_focus(c, x0, top, w, row);
            icon(c, i ? Icon::storage : Icon::folder, x0 + 20, top + row / 2, teal);
            label(c, x0 + 37, top + 1, w - 42, row / 2, ink, i ? "共享设备目录" : "管理 PT 文件空间",
                  w < 220 ? 0 : 1);
            auto &pane = panes[active];
            auto sub = pane.root || pane.archive ? std::string{} : pane.path;
            label(c, x0 + 37, top + row / 2, w - 42, row / 2 - 1, dim,
                  name_line(i ? "选择目录 · 浏览和收发文件" : "管理 /" + sub, w - 42), 0);
        }
    } else if (screen == Screen::transfer) {
        draw_transfer();
    } else if (screen == Screen::document || screen == Screen::discard || screen == Screen::save_confirm) {
        draw_document(c);
    } else if (screen == Screen::results) {
        icon(c, search_running ? Icon::cancel : Icon::back, x0 + 20, y0 + header_h / 2, white);
        label(c, x0 + 39, y0 + 1, w - 45, header_h - 16, white, name_line(query, w - 45), 1);
        std::string count = search_running ? "搜索中  " : "找到 ";
        count += std::to_string(hits.size()) + " 项";
        label(c, x0 + 39, y0 + header_h - 17, w - 45, 16, 0xc9c9c9ff, count, 0);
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
            int y = y0 + header_h + n * row_h;
            if (key_navigation && int(i) == result_focus)
                draw_focus(body, x0, y, w, row_h);
            icon(body, hit.kind == Kind::folder ? Icon::folder : Icon::file, x0 + 20, y + row_h / 2,
                 styles[int(hit.kind)].tint);
            std::string dir = slash == path.npos ? "/" : "/" + std::string(path.substr(0, slash));
            if (row_h < 35) {
                int name_width = (w - 45) * 3 / 5;
                label(body, x0 + 38, y, name_width, row_h, ink, name_line(leaf, name_width), 0);
                int path_width = w - 51 - name_width;
                label(body, x0 + 44 + name_width, y, path_width, row_h, dim, path_line(dir, path_width), 0);
            } else {
                label(body, x0 + 38, y + 1, w - 45, row_h / 2 + 3, ink, name_line(leaf, w - 45));
                label(body, x0 + 38, y + row_h / 2 + 1, w - 45, row_h / 2 - 2, dim, path_line(dir, w - 45), 0);
            }
        }
        if (hits.empty() && !search_running)
            label(c, x0 + 8, y0 + header_h, w - 16, std::max(20, bottom() - header_h), dim,
                  search_note.empty() ? "没有匹配的文件或文件夹" : search_note, 1, 1);
        c.rect(x0, y0 + bottom(), w, 1, edge);
        if (result_pages() > 1) {
            icon(c, Icon::back, x0 + 23, y0 + bottom() + footer_h / 2, result_page ? ink : edge);
            icon(c, Icon::forward, x0 + w - 23, y0 + bottom() + footer_h / 2,
                 int(result_page) + 1 < result_pages() ? ink : edge);
        }
        auto footer = search_note.empty()
                          ? std::to_string(result_page + 1) + " / " + std::to_string(result_pages())
                          : search_note;
        if (result_pages() > 1 || (!search_note.empty() && !hits.empty()))
            label(c, x0 + 35, y0 + bottom(), w - 70, footer_h, dim, footer, 0, 1);
    } else {
        const int top = page_header(), mid = y0 + top / 2;
        icon(c, Icon::back, x0 + 20, mid, white);
        auto heading = screen == Screen::preview       ? title
                       : edit_action == Action::jump_page ? "跳转到页"
                       : edit_action == Action::find_text ? "查找文字"
                       : edit_action == Action::pack   ? "压缩为 ZIP"
                       : edit_action == Action::folder ? "新建文件夹"
                       : edit_action == Action::rename ? "重命名"
                       : edit_action == Action::search ? "搜索子目录"
                       : edit_action == Action::filter ? "筛选文件名"
                                                       : "新建文件";
        bool pencil = screen == Screen::preview && preview_can_edit();
        int heading_width = w - (pencil ? 120 : screen == Screen::preview && showing_info ? 44 : 80);
        label(c, x0 + 40, y0, heading_width, top, white, name_line(heading, heading_width), 1);
        if (pencil)
            icon(c, Icon::rename, x0 + w - 60, mid, white);
        if (screen == Screen::preview && !showing_info)
            icon(c, Icon::info, x0 + w - 20, mid, white);
        if (screen == Screen::edit) {
            icon(c, Icon::check, x0 + w - 20, mid, white);
            sync_editor();
            c.rect(x0 + 10, y0 + top + 38, w - 20, 1, teal);
            label(c, x0 + 10, y0 + top + 42, w - 20, 30, dim,
                  edit_action == Action::jump_page ? "输入目标页码"
                  : edit_action == Action::find_text ? "再次确认同一关键词可查找下一处"
                  : edit_action == Action::search   ? "输入要查找的文件或文件夹名称"
                  : edit_action == Action::filter ? "留空可显示全部文件"
                                                  : "输入名称后确认",
                  0);
        } else {
            label(c, x0 + 8, y0 + top + 2, w - 16, 21, dim, detail, 0);
            if (picture && lines.empty())
                draw_image(c, {x0 + 2, y0 + top + 25, w - 4, h - top - 27}, *picture);
            else {
                if (picture)
                    draw_image(c, {x0 + 8, y0 + top + 23, 40, 40}, *picture);
                for (int n = 0; n < preview_rows() && n + line_offset < int(lines.size()); ++n) {
                    auto &body = cmds[1 + n / 8 % 5];
                    label(body, x0 + 8, y0 + preview_start() + 21 * n, w - 16, 21, ink, lines[n + line_offset], 1);
                }
                if (lines.empty())
                    label(c, x0 + 8, y0 + top + 25, w - 16, h - top - 27, dim, busy ? "正在读取…" : status, 1, 1);
                if (preview_can_scroll()) {
                    if (text_preview && preview_pages() > 1)
                        label(c, x0 + w / 3, y0 + bottom(), w / 3, footer_h, dim,
                              std::to_string(preview_page + 1) + " / " + std::to_string(preview_pages()), 0, 1);
                    icon(c, Icon::back, x0 + w / 4, y0 + bottom() + footer_h / 2, dim);
                    icon(c, Icon::forward, x0 + 3 * w / 4, y0 + bottom() + footer_h / 2, dim);
                }
            }
        }
    }
    full_redraw = !canvas.present(std::span<Commands>(cmds));
    pane_damage = 0;
    dirty = false;
}
