// The native IME sees a single window. Patch offsets refer to the on-disk working copy.
static constexpr size_t document_limit = 64 * 1024, edit_segment = 1536;
State<std::string> document_input{""};
TextInputRef document_ime;
State<TextInputBox> document_box{TextInputBox{}};
struct Change {
    uint64_t page;
    std::string value;
};
struct Patch {
    uint64_t offset;
    std::string before, after;
};
struct Document {
    std::string name, path, backup, original, clean_display, value, message, query;
    std::map<uint64_t, Patch> patches;
    std::vector<Change> undo, redo;
    std::array<unsigned char, 32> fingerprint{};
    uint64_t index = 0, offset = 0, bytes = 0, source_bytes = 0, search_pos = 0;
    int side = 0;
    bool crlf = false, mixed = false, bom = false, hex = false, copy = false, archive = false,
         changed = false, draft_dirty = false;
};
Document doc;
static std::span<const std::byte> text_bytes(std::string_view s) {
    return std::as_bytes(std::span(s.data(), s.size()));
}
static void remember_edit(std::vector<Change> &stack, uint64_t index, const std::string &value) {
    if (stack.size() == 8)
        stack.erase(stack.begin());
    stack.push_back({index, value});
}
void capture_edit() {
    if (document_input.get() == doc.value)
        return;
    remember_edit(doc.undo, doc.index, doc.value);
    doc.redo.clear();
    doc.value = document_input.get();
    doc.search_pos = 0;
    doc.message.clear();
    doc.changed = true;
    refresh();
}
std::optional<std::string> encoded_page() const {
    if (doc.hex) {
        std::string bytes;
        if (!append_hex(doc.value, bytes))
            return {};
        return bytes;
    }
    std::string bytes = doc.bom ? "\xef\xbb\xbf" : "";
    for (char c : doc.value) {
        if (doc.crlf && c == '\n')
            bytes += '\r';
        bytes += c;
    }
    return bytes;
}
#include "paged_editor.inc"

void hide_document_input() {
    (void)document_ime.hide_keyboard();
    document_box.set(TextInputBox{});
}
void leave_document() {
    hide_document_input();
    document_input.set("");
    doc = {};
    screen = Screen::list;
    refresh();
}
Task<void> discard_document() {
    auto r = co_await ctx->fs().remove(doc.backup);
    if (!r && r.error() != Error::not_found)
        co_return r;
    const int s = doc.side;
    leave_document();
    co_return co_await scan(s);
}
void document_back() {
    capture_edit();
    hide_document_input();
    if (stash_window() && doc.patches.empty() && !doc.draft_dirty)
        run(discard_document());
    else
        show(Screen::discard);
}
Task<void> history_window(bool forward) {
    capture_edit();
    auto &from = forward ? doc.redo : doc.undo;
    auto &to = forward ? doc.undo : doc.redo;
    if (from.empty())
        co_return Result<void>{};
    auto &change = from.back();
    if (change.page != doc.index) {
        auto r = co_await turn_window(change.page);
        if (!r || doc.index != change.page)
            co_return r;
    }
    remember_edit(to, doc.index, doc.value);
    doc.value = std::move(change.value);
    from.pop_back();
    document_input.set(doc.value);
    doc.changed = doc.draft_dirty || !doc.patches.empty() || doc.value != doc.clean_display;
    doc.search_pos = 0;
    doc.message.clear();
    co_return Result<void>{};
}
// One pass establishes the source fingerprint while creating the working copy.
Task<std::array<unsigned char, 32>> fingerprint(File &input, uint64_t destination, uint64_t expected) {
    picosha2::hash256_one_by_one hash;
    uint64_t total = 0;
    for (;;) {
        auto n = input.read(transfer_buffer);
        if (!n)
            co_return std::unexpected(n.error());
        if (!*n)
            break;
        if (*n > expected - total)
            co_return std::unexpected(Error::protocol_error);
        const auto *begin = reinterpret_cast<const unsigned char *>(transfer_buffer.data());
        hash.process(begin, begin + *n);
        if (destination) {
            if (auto r = write_handle(destination, std::span(transfer_buffer).first(*n)); !r)
                co_return std::unexpected(r.error());
        }
        total += *n;
        if ((total & 65535) == 0) {
            status = (destination ? "创建工作副本 " : "核对原文件 ") + size_text(total) + " / " +
                     size_text(expected);
            refresh();
        }
        if (cancelled)
            co_return std::unexpected(Error::cancelled);
        if (auto r = co_await ctx->clock().yield(); !r)
            co_return std::unexpected(r.error());
    }
    if (total != expected)
        co_return std::unexpected(Error::protocol_error);
    hash.finish();
    std::array<unsigned char, 32> result;
    hash.get_hash_bytes(result.begin(), result.end());
    co_return result;
}
Task<void> create_backup(File &source) {
    auto tmp =
        co_await ctx->fs().open("editing.tmp", OpenMode::write | OpenMode::create | OpenMode::truncate);
    if (!tmp)
        co_return std::unexpected(tmp.error());
    auto digest = co_await fingerprint(source, tmp->handle(), doc.bytes);
    auto closed = tmp->close();
    if (!digest)
        co_return std::unexpected(digest.error());
    if (!closed)
        co_return closed;
    doc.fingerprint = *digest;
    auto stem = private_path(panes[doc.side].root || doc.archive ? doc.name : doc.path);
    for (unsigned i = 1; i <= 99; ++i) {
        auto name = stem + (i == 1 ? "" : "." + std::to_string(i)) + ".bak";
        auto renamed = co_await ctx->fs().rename("editing.tmp", name);
        if (renamed) {
            doc.backup = std::move(name);
            co_return Result<void>{};
        }
        if (renamed.error() != Error::busy)
            co_return renamed;
    }
    co_return std::unexpected(Error::busy);
}
Task<void> start_document(int s, int i, bool hex = false) {
    auto &pane = panes[s];
    auto &item = pane.rows[i];
    doc = {};
    doc.side = s;
    doc.name = item.entry.bytes;
    doc.path = pane.child(doc.name);
    doc.source_bytes = doc.bytes = item.entry.info.size;
    doc.archive = bool(pane.archive);
    doc.hex = hex;
    doc.copy = doc.archive || (pane.root && !pane.scoped_replace);
    status = "创建 .bak 工作副本";
    refresh();
    bool cached_member = doc.archive && screen == Screen::preview && text_preview;
    auto opened = cached_member ? co_await ctx->fs().open("member.tmp") : co_await readable(s, item);
    if (!opened)
        co_return std::unexpected(opened.error());
    auto result = co_await create_backup(*opened);
    opened->close();
    if (doc.archive && !cached_member)
        (void)co_await ctx->fs().remove("member.tmp");
    if (!result) {
        (void)co_await ctx->fs().remove("editing.tmp");
        co_return result;
    }
    auto file = co_await document_source();
    if (file)
        result = co_await show_window(*file, 0);
    else
        result = std::unexpected(file.error());
    if (file)
        file->close();
    if (!result) {
        (void)co_await ctx->fs().remove(doc.backup);
        co_return result;
    }
    if (cached_member)
        (void)co_await ctx->fs().remove("member.tmp");
    text_preview = false;
    screen = Screen::document;
    release_held_item();
    picture.reset();
    lines.clear();
    status.clear();
    co_return Result<void>{};
}
Task<void> prepare_save() {
    if (!stash_window(true))
        co_return Result<void>{};
    if (!doc.patches.empty()) {
        auto f =
            co_await ctx->fs().open("editing.tmp", OpenMode::create | OpenMode::write | OpenMode::truncate);
        if (!f)
            co_return std::unexpected(f.error());
        auto result = co_await write_windows(f->handle());
        auto closed = f->close();
        if (result)
            result = closed;
        if (result)
            result = co_await ctx->fs().replace("editing.tmp", doc.backup);
        if (!result) {
            (void)co_await ctx->fs().remove("editing.tmp");
            co_return result;
        }
        for (const auto &[index, patch] : doc.patches)
            doc.bytes = doc.bytes - patch.before.size() + patch.after.size();
        doc.patches.clear();
        doc.undo.clear();
        doc.redo.clear();
        doc.draft_dirty = true;
        doc.changed = true;
        doc.search_pos = 0;
        auto source = co_await document_source();
        if (!source)
            co_return std::unexpected(source.error());
        if (auto r = co_await show_window(*source, std::min(doc.index, page_count() - 1)); !r)
            co_return r;
    }
    if (!doc.draft_dirty && !doc.copy) {
        doc.message = "没有待保存的修改";
        doc.changed = false;
        co_return Result<void>{};
    }
    hide_document_input();
    show(Screen::save_confirm);
    co_return Result<void>{};
}
Task<void> publish_document() {
    screen = Screen::document;
    const int side = doc.side;
    std::string name;
    if (!doc.copy) {
        Resource<FileTag> replacement;
        if (panes[side].root) {
            auto dst = co_await stage(side, doc.name, OpenMode::staged_replace);
            if (!dst)
                co_return std::unexpected(dst.error());
            replacement = std::move(*dst);
            auto draft = co_await document_source();
            if (!draft)
                co_return std::unexpected(draft.error());
            if (auto r = co_await stream(*draft, replacement.handle(), doc.bytes); !r)
                co_return r;
        }
        auto original = co_await open(side, doc.path, OpenMode::read);
        if (!original)
            co_return std::unexpected(original.error());
        auto digest = co_await fingerprint(*original, 0, doc.source_bytes);
        original->close();
        if (!digest || *digest != doc.fingerprint) {
            if (!digest && digest.error() != Error::protocol_error)
                co_return std::unexpected(digest.error());
            doc.message = "原文件已变化，工作副本已保留";
            co_return Result<void>{};
        }
        if (replacement) {
            if (auto r = publish(replacement.handle(), doc.bytes); !r)
                co_return r;
            (void)co_await ctx->fs().remove(doc.backup);
        } else if (auto r = co_await ctx->fs().replace(doc.backup, private_path(doc.path)); !r)
            co_return r;
    } else {
        auto dot = doc.name.rfind('.');
        if (dot == 0 || dot == doc.name.npos)
            dot = doc.name.size();
        bool beside = !doc.archive && panes[side].writable;
        for (unsigned n = 1; n <= 99; ++n) {
            name = doc.name.substr(0, dot) + (n == 1 ? " (编辑)" : " (编辑 " + std::to_string(n) + ")") +
                   doc.name.substr(dot);
            Result<void> r;
            if (beside) {
                auto dst = co_await stage(side, name);
                if (!dst)
                    r = std::unexpected(dst.error());
                else {
                    auto source = co_await document_source();
                    if (!source)
                        co_return std::unexpected(source.error());
                    r = co_await stream(*source, dst->handle(), doc.bytes);
                    if (r)
                        r = publish(dst->handle(), doc.bytes);
                }
            } else
                r = co_await ctx->fs().rename(doc.backup, private_path(name));
            if (r) {
                if (beside)
                    (void)co_await ctx->fs().remove(doc.backup);
                break;
            }
            if (r.error() != Error::busy || n == 99)
                co_return r;
        }
    }
    leave_document();
    status = name.empty() ? "已替换原文件" : "已另存为 " + name;
    auto r = co_await scan(side);
    if (r && !panes[side].root && !panes[1 - side].root && !panes[1 - side].archive &&
        panes[side].path == panes[1 - side].path)
        r = co_await scan(1 - side);
    co_return r;
}
int document_button() const { return w < 220 ? 26 : w < 360 ? 33 : 40; }
void draw_document(Commands &c) {
    bool discard = screen == Screen::discard;
    int button = document_button(), top_bar = page_header(), mid = y0 + top_bar / 2;
    int title_width = w - (doc.hex ? 4 : 5) * button;
    icon(c, Icon::back, x0 + button / 2, mid, white);
    label(c, x0 + button, y0, title_width, top_bar, white,
          title_width >= 18 ? name_line((doc.changed ? "* " : "") + doc.name, title_width) : "", 0);
    if (!doc.hex)
        icon(c, Icon::search, x0 + w - 7 * button / 2, mid, white);
    icon(c, Icon::undo, x0 + w - 5 * button / 2, mid, doc.undo.empty() ? dim : white);
    icon(c, Icon::redo, x0 + w - 3 * button / 2, mid, doc.redo.empty() ? dim : white);
    icon(c, Icon::save, x0 + w - button / 2, mid, white);
    if ((screen == Screen::save_confirm || discard) && key_navigation)
        draw_focus(c, x0 + choice_focus * (w / 2), y0 + h / 2, w / 2, confirm_footer());
    if (screen == Screen::save_confirm) {
        label(c, x0 + 8, y0 + top_bar, w - 16, h / 2 - top_bar, ink,
              doc.copy ? "确认另存编辑后的副本？" : "用 .bak 替换原文件？", w < 220 ? 0 : 1, 1);
        label(c, x0, y0 + h / 2, w / 2, confirm_footer(), teal, "继续编辑", 0, 1);
        label(c, x0 + w / 2, y0 + h / 2, w / 2, confirm_footer(), teal, "确认保存", 0, 1);
        return;
    }
    if (discard) {
        label(c, x0 + 8, y0 + top_bar, w - 16, h / 2 - top_bar, ink, "放弃未保存的修改？", w < 220 ? 0 : 1, 1);
        label(c, x0, y0 + h / 2, w / 2, confirm_footer(), teal, "继续编辑", 0, 1);
        label(c, x0 + w / 2, y0 + h / 2, w / 2, confirm_footer(), 0xb44741ff, "放弃修改", 0, 1);
        return;
    }
    const auto &message = doc.message.empty() ? status : doc.message;
    if (!message.empty() || doc.copy) {
        auto hint = !message.empty() ? message
                                     : (!doc.archive && panes[doc.side].writable ? "将另存到当前目录"
                                                                                 : "将另存到文件空间");
        label(c, x0 + 8, y0 + top_bar, w - 16, 22, teal, name_line(hint, w - 16), 0);
    }
    int top = top_bar + ((!message.empty() || doc.copy) ? 24 : 3);
    document_box.set(TextInputBox{{x0 + 6, y0 + top, w - 12, bottom() - top}, !busy, Font::body, ink});
    c.rect(x0, y0 + bottom(), w, 1, edge);
    std::string meta = (doc.hex ? "HEX  " : "UTF-8  ") + std::to_string(doc.index + 1) + " / " +
                       std::to_string(page_count());
    label(c, x0 + 28, y0 + bottom(), w - 56, footer_h, dim, meta, 0, 1);
    if (doc.index)
        icon(c, Icon::back, x0 + 17, y0 + bottom() + footer_h / 2, teal);
    if (doc.index + 1 < page_count())
        icon(c, Icon::forward, x0 + w - 18, y0 + bottom() + footer_h / 2, teal);
}
void tap_document(int x, int y) {
    if (screen == Screen::save_confirm) {
        if (y >= h / 2 && y < h / 2 + confirm_footer()) {
            if (x >= w / 2)
                run(publish_document());
            else {
                screen = Screen::document;
                refresh();
            }
        }
        return;
    }
    if (screen == Screen::discard) {
        if (y >= h / 2 && y < h / 2 + confirm_footer()) {
            if (x >= w / 2)
                run(discard_document());
            else {
                screen = Screen::document;
                refresh();
            }
        }
        return;
    }
    const int button = document_button();
    if (y < page_header()) {
        if (x < button)
            document_back();
        else if (x >= w - button) {
            (void)document_ime.hide_keyboard();
            run(prepare_save());
        } else if (x >= w - 3 * button)
            run(history_window(x >= w - 2 * button));
        else if (!doc.hex && x >= w - 4 * button) {
            capture_edit();
            hide_document_input();
            action(Action::find_text);
        }
    } else if (y >= bottom()) {
        capture_edit();
        if (x < 38 && doc.index)
            run(turn_window(doc.index - 1));
        else if (x >= w - 38 && doc.index + 1 < page_count())
            run(turn_window(doc.index + 1));
        else if (x >= 38 && x < w - 38 && page_count() > 1) {
            hide_document_input();
            action(Action::jump_page);
        }
    }
}
