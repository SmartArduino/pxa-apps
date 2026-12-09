// SPDX-License-Identifier: MIT
#include "model.hpp"
#include "hex_text.hpp"
#include "lan_files.hpp"
#include "vendor/picosha2/picosha2.h"
#include <pxa_clock.h>
#include "icons.hpp"
#include "preview.hpp"
#include "zip_writer.hpp"
#include <pxa/canvas_geometry.hpp>
#include <pxa/canvas.hpp>
#include <pxa/ui_environment.hpp>
#include <pxa/ui_layout.hpp>
#include <pxa/ui_gesture.hpp>
#include <ctime>
#include <list>

namespace {
using namespace pxa;
using namespace pxa::ui;
using namespace files;
constexpr auto dir_mode = OpenMode::read | OpenMode::directory;
constexpr auto exclusive = OpenMode::write | OpenMode::create | OpenMode::exclusive;
constexpr unsigned per_page = 48;
constexpr uint32_t ink = 0x242424ff, dim = 0x717171ff, teal = 0x356ca7ff, bar = 0x303030ff, white = 0xffffffff,
                   paper = 0xfafafaff, edge = 0xdadadaff, mint = 0xdeebfaff, amber = 0xf2f2f2ff;
enum class Screen { list, menu, edit, confirm, preview, results, document, discard, save_confirm, drawer, share_choice, transfer };
enum class PageTurn { reset, next, previous };
enum class Action {
    find_text,
    jump_page,
    lan,
    exit_app,
    unpack_package,
    external_default,
    storage,
    local,
    folder,
    file,
    rename,
    remove,
    copy,
    move,
    filter,
    refresh,
    sync,
    info,
    extract,
    extract_all,
    pack,
    extract_zip,
    edit_text,
    open_as,
    external_view,
    open_default,
    open_text,
    open_hex,
    bookmark,
    bookmarks,
    go_bookmark,
    search,
    order_menu,
    set_order
};
struct Thumb {
    int side, index;
    unsigned revision;
    Asset asset;
};
using Commands = CanvasCommands<4000>;
struct Manager {
    Context *ctx = nullptr;
    Environment<> env;
    CanvasRef canvas;
    State<std::string> input{""};
    TextInputRef editor;
    State<TextInputBox> editor_box{TextInputBox{{}, false, Font::body, ink}};
    Permission permission;
    std::array<Commands, 6> frame_commands;
    bool full_redraw = true;
    unsigned pane_damage = 0;
    Pane panes[2];
    struct Location {
        std::array<std::byte, 16> grant;
        std::string path;
    };
    struct History {
        std::vector<Location> visits;
        size_t index = 0;
    };
    History history[2];
    struct Bookmark {
        Location place;
        bool folder = false;
    };
    std::array<std::optional<Bookmark>, 8> bookmarks;
    std::vector<size_t> bookmark_slots;
    bool panel = false, exit_requested = false;
    int held_index = -1, held_side = 0;
    unsigned held_revision = 0;
    Action viewer = Action::open_default;
    std::list<Thumb> thumbs;
    std::optional<Asset> picture;
    std::vector<std::string> lines;
    uint64_t preview_bytes = 0, preview_page = 0;
    bool text_preview = false;
    std::string title, detail, status;
    std::vector<std::pair<Action, std::string>> choices;
    std::array<std::byte, 16 * 1024> transfer_buffer;
    Screen screen = Screen::list;
    Action edit_action = Action::file, confirm_action = Action::remove;
    int active = 0, x0 = 0, y0 = 0, w = 320, h = 240, row_h = 26, line_offset = 0;
    bool single_pane = false;
    int list_top = 34, header_h = 34, footer_h = 30;
    int finger_side = 0, down_x = 0, down_y = 0;
    bool visible = false, started = false, busy = false, thumb_running = false, dirty = true;
    bool extracting = false, cancelled = false, showing_info = false, pending_info = false;
    int dispatch_index = 0;
    int preview_side = 0, preview_index = 0;
    uint64_t last_motion = 0;
    PointerCapture capture;
    PressGesture press;
    pxa::input::Controller controller;
    bool key_navigation = false;
    int choice_focus = 0, menu_first = 0, result_focus = -1;
    uint32_t repeat_key = 0;
    uint64_t repeat_at = 0;
    static uint64_t now() {
        timespec t{};
        clock_gettime(CLOCK_MONOTONIC, &t);
        return uint64_t(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
    }
    int bottom() const { return h - footer_h; }
    int page_header() const { return h < 340 ? 34 : 44; }
    int confirm_footer() const { return h < 200 ? 34 : 42; }
    PixelRect confirm_bounds() const {
        int width = std::min(364, w - 8), height = std::min(144, h - 8);
        return {(w - width) / 2, (h - height) / 2, width, height};
    }
    bool pane_visible(int side) const { return !single_pane || side == active; }
    int pane_at(int x) const { return single_pane ? active : int(x >= w / 2); }
    int parent_rows(const Pane &p) const { return p.archive || !p.path.empty(); }
    int pane_rows(const Pane &p) const { return parent_rows(p) + p.rows.size() + (p.more || p.page); }
    void layout_scroll(Pane &p) { p.scroll.layout(list_top, bottom(), row_h, pane_rows(p)); }
    void refresh_pane(int side) {
        pane_damage |= 1u << side;
        dirty = true;
        if (visible)
            set_ticking(true);
    }
    void refresh() {
        full_redraw = true;
        dirty = true;
        if (visible)
            set_ticking(true);
    }
    void show(Screen next) {
        screen = next;
        choice_focus = menu_first = 0;
        repeat_key = 0;
        refresh();
    }
    std::string private_path(std::string_view path) const {
        return path.empty() ? "files" : join("files", path);
    }
    Task<File> open(int s, std::string_view path, OpenMode mode) {
        return panes[s].root ? panes[s].root.open(path, mode) : ctx->fs().open(private_path(path), mode);
    }
    void expire(int s) {
        ++panes[s].revision;
        panes[s].labels.clear();
        full_redraw = true;
        thumbs.remove_if([&](const auto &t) { return t.side == s; });
    }
#include "browse.inc"
    Task<void> scan(int s, unsigned target = 0, PageTurn turn = PageTurn::reset, std::string_view locate = {}) {
        auto &p = panes[s];
        if (turn == PageTurn::reset) {
            p.sorted_index = {};
            p.page = 0;
        }
        std::optional<Item> boundary;
        if ((p.order != Order::fast || p.archive) && turn != PageTurn::reset && !p.rows.empty())
            boundary = turn == PageTurn::next ? p.rows.back() : p.rows.front();
        expire(s);
        p.focus = -1;
        p.rows.clear();
        p.scroll.reset();
        p.more = false;
        if (p.order != Order::fast || p.archive) {
            p.cursor.close();
            p.cursor_root.close();
            p.lookahead.reset();
            co_return co_await sorted_page(s, target, turn, std::move(boundary), locate);
        }
        if (turn != PageTurn::next) {
            p.cursor.close();
            p.cursor_root.close();
            p.lookahead.reset();
            p.page = 0;
            if (p.root && p.path.empty()) {
                auto f = co_await ctx->fs().open_grant(permission, p.grant);
                if (!f)
                    co_return std::unexpected(f.error());
                p.cursor_root = std::move(*f);
            } else {
                auto f = co_await open(s, p.path, dir_mode);
                if (!f)
                    co_return std::unexpected(f.error());
                p.cursor = std::move(*f);
            }
        } else
            ++p.page;
        auto page = std::move(p.rows);
        for (;;) {
            page.clear();
            if (p.lookahead) {
                page.push_back(std::move(*p.lookahead));
                p.lookahead.reset();
            }
            for (;;) {
                auto next = p.cursor_root ? co_await p.cursor_root.next() : co_await p.cursor.next();
                if (!next)
                    co_return std::unexpected(next.error());
                if (!*next)
                    break;
                auto &e = **next;
                if (!matches_name(e.name(), p.filter))
                    continue;
                auto kind = classify(e);
                Item item{std::move(e), kind};
                if (page.size() == per_page) {
                    p.lookahead.emplace(std::move(item));
                    break;
                }
                page.push_back(std::move(item));
            }
            p.more = bool(p.lookahead);
            if (!p.more || (locate.empty() ? p.page >= target
                                           : std::any_of(page.begin(), page.end(), [&](const Item &item) {
                                                 return item.entry.name() == locate;
                                             })))
                break;
            ++p.page;
        }
        if (!p.more) {
            p.cursor.close();
            p.cursor_root.close();
        }
        std::sort(page.begin(), page.end(), [](const Item &a, const Item &b) {
            if ((a.kind == Kind::folder) != (b.kind == Kind::folder))
                return a.kind == Kind::folder;
            return a.entry.bytes < b.entry.bytes;
        });
        p.rows = std::move(page);
        remember(s);
        refresh();
        co_return Result<void>{};
    }
    Location location(int s) const {
        const auto &p = panes[s];
        return {p.root ? p.grant : std::array<std::byte, 16>{}, p.path};
    }
    void remember(int s) {
        auto &hist = history[s];
        auto place = location(s);
        if (!hist.visits.empty() && hist.visits[hist.index].grant == place.grant &&
            hist.visits[hist.index].path == place.path)
            return;
        if (!hist.visits.empty())
            hist.visits.resize(hist.index + 1);
        if (hist.visits.size() == 20)
            hist.visits.erase(hist.visits.begin());
        hist.visits.push_back(std::move(place));
        hist.index = hist.visits.size() - 1;
    }
    Task<void> visit(int s, Location dest, int history_index = -1, std::string_view locate = {}) {
        auto &p = panes[s];
        auto current = location(s);
        if (current.grant != dest.grant) {
            if (dest.grant == std::array<std::byte, 16>{}) {
                p.root.close();
                p.writable = true;
                (void)co_await ctx->storage().remove(key(s));
            } else {
                if (auto result = co_await attach(s, dest.grant); !result)
                    co_return result;
                (void)co_await ctx->storage().set(key(s), dest.grant);
            }
        }
        p.archive.reset();
        p.path = std::move(dest.path);
        p.filter.clear();
        if (history_index >= 0)
            history[s].index = history_index;
        co_return co_await scan(s, 0, PageTurn::reset, locate);
    }
    void travel(int delta) {
        if (panes[active].archive) {
            if (delta < 0)
                up();
            return;
        }
        auto &hist = history[active];
        int i = int(hist.index) + delta;
        if (i >= 0 && i < int(hist.visits.size()))
            run(visit(active, hist.visits[i], i));
    }
    const char *key(int s) { return s ? "right.grant" : "left.grant"; }
    Task<void> get_permission() {
        if (!permission) {
            auto perm = co_await ctx->permissions().acquire("fs.user-directory", "read-write");
            if (!perm)
                co_return std::unexpected(perm.error());
            permission = std::move(*perm);
        }
        co_return Result<void>{};
    }
    Task<void> attach(int s, std::array<std::byte, 16> id) {
        auto dir = co_await ctx->fs().open_grant(permission, id);
        if (!dir)
            co_return std::unexpected(dir.error());
        auto info = co_await dir->info();
        auto &p = panes[s];
        p.writable = info && info->supports_staged_create();
        p.scoped_replace = info && info->supports_staged_replace();
        p.archive.reset();
        p.root = std::move(*dir);
        p.grant = id;
        p.path.clear();
        p.filter.clear();
        co_return Result<void>{};
    }
    Task<void> choose(int s, bool exporting = false) {
        if (auto ok = co_await get_permission(); !ok)
            co_return ok;
        // FS REQUEST_ACCESS with read/enumerate/write/create. The C++ helper
        // currently requests only read/enumerate. Keep the persistent ID only.
        const std::string_view purpose =
            exporting ? "选择导出副本的目录，供其他应用打开" : "选择此窗格的目录，可浏览并接收文件";
        std::array<std::byte, 160> packet{};
        wire::put64(packet.data(), permission.handle());
        wire::put32(&packet[8], 15);
        wire::put32(&packet[12], 1);
        wire::put16(&packet[16], purpose.size());
        memcpy(&packet[18], purpose.data(), purpose.size());
        auto e = co_await ctx->request(5, 10, std::span(packet).first(18 + purpose.size()), true);
        if (!e)
            co_return std::unexpected(e.error());
        auto body = wire::result_body(e->payload);
        if (!body)
            co_return std::unexpected(body.error());
        auto returned = wire::result_resource<FileTag>(ctx->transport(), *body);
        if (body->size() != 28 || !returned)
            co_return std::unexpected(Error::protocol_error);
        std::array<std::byte, 16> id;
        std::copy_n(body->data() + 12, 16, id.begin());
        returned.close();
        if (auto ok = co_await attach(s, id); !ok)
            co_return ok;
        (void)co_await ctx->storage().set(key(s), id);
        co_return co_await scan(s);
    }
    Task<void> local(int s) {
        auto &p = panes[s];
        p.archive.reset();
        p.root.close();
        p.path.clear();
        p.filter.clear();
        p.writable = true;
        (void)co_await ctx->storage().remove(key(s));
        co_return co_await scan(s);
    }
    Task<void> initialize() {
        auto created = co_await ctx->fs().make_directory("files");
        (void)co_await load_bookmarks();
        for (auto temporary :
             {"thumb.tmp", "preview.tmp", "member.tmp", "archive.tmp", "transfer.tmp", "editing.tmp", "lan-incoming.tmp"})
            (void)co_await ctx->fs().remove(temporary);
        for (auto tree : {"copy.tree", "deleted.tree"})
            (void)co_await clear_tree(tree);
        if (created) {
            for (auto name : {"收件箱", "图片", "文档"}) {
                if (auto r = co_await ctx->fs().make_directory(private_path(name)); !r)
                    co_return r;
            }
        }

        for (int s = 0; s < 2; ++s) {
            std::array<std::byte, 16> id{};
            std::array<std::byte, 1> order{};
            auto preference = co_await ctx->storage().get(order_key(s), order);
            if (preference && *preference == 1 && unsigned(order[0]) < std::size(orders))
                panes[s].order = Order(order[0]);
            auto saved = co_await ctx->storage().get(key(s), id);
            if (saved && *saved == id.size()) {
                if (auto perm = co_await get_permission(); perm) {
                    if (!(co_await attach(s, id)))
                        status = "上次的目录不可用，可重新选择";
                }
            }
            if (auto r = co_await scan(s); !r)
                co_return r;
        }
        co_return Result<void>{};
    }
    static const char *explain(Error e) {
        switch (e) {
        case Error::invalid_argument:
            return "名称、路径或操作参数无效";
        case Error::busy:
            return "已有同名项、目录非空或文件正被占用";
        case Error::quota_exceeded:
            return "存储空间或应用配额不足";
        case Error::denied:
            return "此位置没有所需权限";
        case Error::cancelled:
            return "已取消";
        case Error::not_found:
            return "文件或目录已不存在";
        case Error::unsupported:
            return "此设备或文件格式不支持该操作";
        case Error::limit_exceeded:
            return "已达到文件或路径长度限制";
        case Error::protocol_error:
            return "文件格式无效或内容已变化";
        default:
            return "读写失败，请检查存储后重试";
        }
    }
    void release_held_item() {
        if (held_index >= 0 && panes[held_side].revision == held_revision)
            panes[held_side].rows[held_index].selected = false;
        held_index = -1;
    }
    Task<void> finish(Task<void> task) {
        auto result = co_await std::move(task);
        busy = false;
        release_held_item();
        if (!result)
            status = explain(result.error());
        refresh();
        co_return Result<void>{};
    }
    void run(Task<void> task) {
        if (busy)
            return;
        busy = true;
        cancelled = false;
        status.clear();
        refresh();
        if (!ctx->tasks().start(finish(std::move(task)))) {
            busy = false;
            status = "任务资源不足";
        }
    }
    std::vector<int> selected() const {
        std::vector<int> result;
        for (unsigned i = 0; i < panes[active].rows.size(); ++i)
            if (panes[active].rows[i].selected)
                result.push_back(i);
        return result;
    }
    Task<Resource<FileTag>> stage(int side, std::string_view leaf, OpenMode mode = OpenMode::staged_create) {
        // OPEN_STAGED accepts a leaf relative to its immediate directory.
        // Keep both handles alive across the asynchronous open.
        auto &p = panes[side];
        File parent;
        if (!p.path.empty()) {
            auto opened = co_await p.root.open(p.path, dir_mode);
            if (!opened)
                co_return std::unexpected(opened.error());
            parent = std::move(*opened);
        }
        Bytes packet(14 + leaf.size());
        wire::put64(packet.data(), parent ? parent.handle() : p.root.handle());
        wire::put32(&packet[8], uint32_t(mode));
        wire::put16(&packet[12], leaf.size());
        memcpy(&packet[14], leaf.data(), leaf.size());
        auto event = co_await ctx->request(5, 11, packet, true);
        if (!event)
            co_return std::unexpected(event.error());
        auto body = wire::result_body(event->payload);
        if (!body)
            co_return std::unexpected(body.error());
        auto file = wire::result_resource<FileTag>(ctx->transport(), *body);
        if (body->size() != 28 || !file || (*body)[8] != std::byte{1})
            co_return std::unexpected(Error::protocol_error);
        co_return file;
    }
    Result<void> publish(uint64_t handle, uint64_t size) {
        std::array<std::byte, 8> bytes;
        wire::put64(bytes.data(), size);
        auto status = ctx->transport().io(handle, 18, bytes);
        if (!status)
            return std::unexpected(status.error());
        if (*status)
            return std::unexpected(Error::protocol_error);
        return {};
    }
    Task<void> stream(File &source, uint64_t destination, uint64_t size) {
        uint64_t done = 0;
        uint64_t last_yield = now(), last_progress = last_yield;
        for (;;) {
            auto n = source.read(transfer_buffer);
            if (!n)
                co_return std::unexpected(n.error());
            if (extracting && cancelled)
                co_return std::unexpected(Error::cancelled);
            if (!*n)
                break;
            if (*n > size - done)
                co_return std::unexpected(Error::io_error);
            auto remaining = std::span<std::byte>(transfer_buffer).first(*n);
            while (!remaining.empty()) {
                auto wrote = ctx->transport().io(destination, 2, remaining);
                if (!wrote)
                    co_return std::unexpected(wrote.error());
                if (!*wrote || *wrote > remaining.size())
                    co_return std::unexpected(Error::io_error);
                remaining = remaining.subspan(*wrote);
            }
            done += *n;
            const auto time = now();
            if (time - last_progress >= 150) {
                status = "复制 " + size_text(done) + " / " + size_text(size);
                refresh();
                last_progress = time;
            }
            if (time - last_yield >= 12) {
                if (auto ok = co_await ctx->clock().yield(); !ok)
                    co_return ok;
                last_yield = now();
            }
        }
        if (done != size)
            co_return std::unexpected(Error::io_error);
        co_return Result<void>{};
    }
    struct Walk {
        std::string relative;
        File directory;
    };
    // All cleanup paths are app-private. Keep one cursor per depth and yield
    // on every directory read. Files are never accumulated into a tree in RAM.
    Task<void> clear_tree(const std::string base) {
        auto root = co_await ctx->fs().directory(base);
        if (!root) {
            if (root.error() == Error::not_found)
                co_return Result<void>{};
            co_return std::unexpected(root.error());
        }
        std::vector<Walk> stack;
        stack.push_back({base, std::move(*root)});
        while (!stack.empty()) {
            auto &frame = stack.back();
            auto next = co_await frame.directory.next();
            if (!next)
                co_return std::unexpected(next.error());
            if (!*next) {
                auto path = std::move(frame.relative);
                stack.pop_back();
                if (auto r = co_await ctx->fs().remove(path); !r)
                    co_return r;
            } else {
                auto path = join(frame.relative, (**next).name());
                if ((**next).info.kind == FileKind::directory) {
                    auto dir = co_await ctx->fs().directory(path);
                    if (!dir)
                        co_return std::unexpected(dir.error());
                    stack.push_back({std::move(path), std::move(*dir)});
                } else if (auto r = co_await ctx->fs().remove(path); !r)
                    co_return r;
            }
        }
        co_return Result<void>{};
    }
    Task<void> fill_tree(int s, std::string from) {
        auto root = co_await open(s, from, dir_mode);
        if (!root)
            co_return std::unexpected(root.error());
        std::vector<Walk> stack;
        stack.push_back({{}, std::move(*root)});
        while (!stack.empty()) {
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
            auto src = join(from, rel), dst = join("copy.tree", rel);
            if (entry.info.kind == FileKind::directory) {
                auto dir = co_await open(s, src, dir_mode);
                if (!dir)
                    co_return std::unexpected(dir.error());
                if (auto r = co_await ctx->fs().make_directory(dst); !r)
                    co_return r;
                stack.push_back({std::move(rel), std::move(*dir)});
            } else {
                auto file = co_await open(s, src, OpenMode::read);
                if (!file)
                    co_return std::unexpected(file.error());
                auto dest = co_await ctx->fs().open(dst, exclusive);
                if (!dest)
                    co_return std::unexpected(dest.error());
                if (auto r = co_await stream(*file, dest->handle(), entry.info.size); !r)
                    co_return r;
                if (auto r = dest->close(); !r)
                    co_return r;
            }
        }
        co_return Result<void>{};
    }
    Task<void> remove_item(int s, const Item &item) {
        auto src = private_path(panes[s].child(item.entry.name()));
        if (item.kind != Kind::folder)
            co_return co_await ctx->fs().remove(src);
        if (auto r = co_await clear_tree("deleted.tree"); !r)
            co_return r;
        if (auto r = co_await ctx->fs().rename(src, "deleted.tree"); !r)
            co_return r;
        co_return co_await clear_tree("deleted.tree");
    }
    Task<void> copy_one(int s, const Item &item, bool move) {
        int d = 1 - s;
        auto from = panes[s].child(item.entry.name()), to = panes[d].child(item.entry.name());
        if (!panes[s].root && !panes[d].root && move)
            co_return co_await ctx->fs().rename(private_path(from), private_path(to));
        if (!panes[d].root) {
            if (auto existing = co_await ctx->fs().stat(private_path(to)); existing)
                co_return std::unexpected(Error::busy);
            else if (existing.error() != Error::not_found)
                co_return std::unexpected(existing.error());
        }
        if (item.kind == Kind::folder) {
            if (panes[d].root || move)
                co_return std::unexpected(Error::unsupported);
            if (!panes[s].root && to.starts_with(from + "/"))
                co_return std::unexpected(Error::invalid_argument);
            if (auto r = co_await clear_tree("copy.tree"); !r)
                co_return r;
            if (auto r = co_await ctx->fs().make_directory("copy.tree"); !r)
                co_return r;
            auto r = co_await fill_tree(s, from);
            if (r)
                r = co_await ctx->fs().rename("copy.tree", private_path(to));
            if (!r)
                (void)co_await clear_tree("copy.tree");
            co_return r;
        }
        if (move && panes[s].root)
            co_return std::unexpected(Error::unsupported);
        auto source = co_await open(s, from, OpenMode::read);
        if (!source)
            co_return std::unexpected(source.error());
        uint64_t size = item.entry.info.size;
        Result<void> ok{};
        if (panes[d].root) {
            auto target = co_await stage(d, item.entry.name());
            if (!target)
                co_return std::unexpected(target.error());
            ok = co_await stream(*source, target->handle(), size);
            if (ok)
                ok = publish(target->handle(), size);
        } else {
            // This temporary file is outside the browsable tree.
            auto tmp = co_await ctx->fs().open("transfer.tmp",
                                               OpenMode::write | OpenMode::create | OpenMode::truncate);
            if (!tmp)
                co_return std::unexpected(tmp.error());
            ok = co_await stream(*source, tmp->handle(), size);
            auto closed = tmp->close();
            if (ok && !closed)
                ok = closed;
            if (ok)
                ok = co_await ctx->fs().rename("transfer.tmp", private_path(to));
            if (!ok)
                (void)co_await ctx->fs().remove("transfer.tmp");
        }
        source->close();
        if (ok && move)
            ok = co_await ctx->fs().remove(private_path(from));
        co_return ok;
    }
    Task<void> batch(Action action) {
        int s = active;
        if (panes[s].archive || (action != Action::remove && panes[1 - s].archive))
            co_return std::unexpected(Error::denied);
        auto indices = selected();
        unsigned done = 0;
        std::string message;
        for (int i : indices) {
            const auto &item = panes[s].rows[i];
            auto result = action == Action::remove ? co_await remove_item(s, item)
                                                   : co_await copy_one(s, item, action == Action::move);
            if (!result) {
                message = clipped(item.entry.name(), 35) + " · " + explain(result.error());
                break;
            }
            ++done;
        }
        auto a = co_await scan(s);
        auto b = co_await scan(1 - s);
        status = message.empty() ? "已完成 " + std::to_string(done) + " 项"
                                 : std::to_string(done) + " 项完成 · " + message;
        if (!a)
            co_return a;
        co_return b;
    }
    Task<void> named(Action action, std::string name) {
        auto &p = panes[active];
        Result<void> ok{};
        if (action == Action::filter) {
            p.filter = lower(name);
            co_return co_await scan(active);
        }
        if (p.archive)
            co_return std::unexpected(Error::denied);
        if (!fs_detail::valid_path(name) || name.find('/') != name.npos)
            co_return std::unexpected(Error::invalid_argument);
        auto to = p.child(name);
        if (action == Action::rename) {
            auto sel = selected();
            if (sel.size() != 1)
                co_return std::unexpected(Error::bad_state);
            ok = co_await ctx->fs().rename(private_path(p.child(p.rows[sel.front()].entry.name())),
                                           private_path(to));
        } else if (action == Action::folder)
            ok = co_await ctx->fs().make_directory(private_path(to));
        else if (p.root) {
            auto file = co_await stage(active, name);
            if (!file)
                co_return std::unexpected(file.error());
            ok = publish(file->handle(), 0);
        } else {
            auto file = co_await open(active, to, exclusive);
            if (!file)
                co_return std::unexpected(file.error());
        }
        if (!ok)
            co_return ok;
        if (auto a = co_await scan(active); !a)
            co_return a;
        co_return co_await scan(1 - active);
    }
    Task<Asset> decode(File file, uint64_t bytes, int width, int height) {
        if (!bytes || bytes > 16777216)
            co_return std::unexpected(Error::limit_exceeded);
        ImageDecodeOptions o{uint16_t(width), uint16_t(height), uint32_t(width * height), uint32_t(bytes),
                             ImageFormats::any};
        co_return co_await ctx->assets().decode_image(std::move(file), o);
    }
    Task<Asset> icon_image(Bytes data, bool small) {
        if (data.empty())
            co_return std::unexpected(Error::not_found);
        const char *path = small ? "thumb.tmp" : "preview.tmp";
        auto f = co_await ctx->fs().open(path, OpenMode::create | OpenMode::write | OpenMode::truncate);
        if (!f)
            co_return std::unexpected(f.error());
        auto ok = write_all(*f, data);
        f->close();
        auto size = data.size();
        Bytes{}.swap(data);
        if (!ok) {
            (void)co_await ctx->fs().remove(path);
            co_return std::unexpected(ok.error());
        }
        auto src = co_await ctx->fs().open(path);
        auto img = src ? co_await decode(std::move(*src), size, small ? 40 : 120, small ? 40 : 120)
                       : Result<Asset>(std::unexpected(src.error()));
        (void)co_await ctx->fs().remove(path);
        co_return img;
    }
    Task<Asset> thumbnail(int s, std::string name, Kind kind, uint64_t size) {
        auto f = co_await open(s, name, OpenMode::read);
        if (!f)
            co_return std::unexpected(f.error());
        if (kind == Kind::image)
            co_return co_await decode(std::move(*f), size, 40, 40);
        auto pkg = co_await read_package(*f, size);
        f->close();
        if (!pkg)
            co_return std::unexpected(pkg.error());
        co_return co_await icon_image(std::move(pkg->icon), true);
    }
    Task<void> load_thumb(int s, int index, unsigned rev, std::string name, Kind kind, uint64_t size) {
        auto img = co_await thumbnail(s, std::move(name), kind, size);
        if (img && panes[s].revision == rev) {
            if (thumbs.size() >= 12) {
                auto &old = thumbs.back();
                auto &p = panes[old.side];
                if (old.revision == p.revision)
                    p.rows[old.index].attempted = false;
                thumbs.pop_back();
            }
            thumbs.push_front({s, index, rev, std::move(*img)});
            refresh();
        }
        thumb_running = false;
        co_return Result<void>{};
    }
    const Asset *visible_thumbnail(int side, int index) const {
        if (index < 0 || panes[side].archive)
            return nullptr;
        const auto &p = panes[side];
        for (const auto &thumb : thumbs) {
            if (thumb.side == side) {
                if (thumb.index == index)
                    return &thumb.asset;
                continue;
            }
            // When both panes show the same file, one Host image suffices.
            const auto &other = panes[thumb.side];
            if (other.archive || bool(p.root) != bool(other.root) || (p.root && p.grant != other.grant) ||
                p.path != other.path)
                continue;
            const auto &a = p.rows[index].entry;
            const auto &b = other.rows[thumb.index].entry;
            if (a.bytes == b.bytes && a.info.size == b.info.size)
                return &thumb.asset;
        }
        return nullptr;
    }
    void warm() {
        if (thumb_running || busy || screen != Screen::list || now() - last_motion < 160)
            return;
        unsigned candidates = 0;
        for (int side : {active, 1 - active}) {
            auto &p = panes[side];
            if (!pane_visible(side) || p.archive)
                continue;
            int first_item = parent_rows(p);
            for (int i = std::max(0, p.scroll.first() - first_item);
                 i < int(p.rows.size()) && p.scroll.y(i + first_item) < bottom(); ++i) {
                auto &item = p.rows[i];
                if (item.kind != Kind::image && item.kind != Kind::package)
                    continue;
                if (++candidates > 12)
                    return;
                if (item.attempted || visible_thumbnail(side, i))
                    continue;
                // Evict a thumbnail outside the current view before allocating another Host image.
                if (thumbs.size() >= 12) {
                    auto old = std::find_if(thumbs.rbegin(), thumbs.rend(), [&](auto &t) {
                        auto &q = panes[t.side];
                        int row = t.index + parent_rows(q);
                        return !pane_visible(t.side) || row < q.scroll.first() || q.scroll.y(row) >= bottom();
                    });
                    if (old == thumbs.rend())
                        return;
                    panes[old->side].rows[old->index].attempted = false;
                    thumbs.erase(std::next(old).base());
                    refresh();
                }
                item.attempted = thumb_running = true;
                if (!ctx->tasks().start(load_thumb(side, i, p.revision, p.child(item.entry.name()), item.kind,
                                                   item.entry.info.size)))
                    thumb_running = item.attempted = false;
                return;
            }
        }
    }
    void wrap(std::string_view value) {
        const int columns = std::max(12, (w - 28) / 9);
        int used = 0;
        std::string row;
        for (size_t i = 0; i < value.size();) {
            unsigned b = uint8_t(value[i]);
            size_t n = b < 128 ? 1 : (b < 224 ? 2 : (b < 240 ? 3 : 4));
            if (n > value.size() - i)
                break;
            if (b == '\n' || used + (n == 1 ? 1 : 2) > columns) {
                lines.push_back(row);
                row.clear();
                used = 0;
            }
            if (b != '\r' && b != '\n') {
                if (b < 32)
                    row += ' ';
                else
                    row.append(value.substr(i, n));
                used += n == 1 ? 1 : 2;
            }
            i += n;
        }
        if (!row.empty())
            lines.push_back(row);
    }
#include "archive_ui.inc"
#include "pack_ui.inc"
#include "bookmarks.inc"
#include "properties.inc"
#include "text_editor.inc"
#include "navigation.inc"
    uint64_t preview_pages() const { return preview_bytes ? (preview_bytes - 1) / edit_segment + 1 : 1; }
    bool preview_can_scroll() const {
        return int(lines.size()) > preview_rows() || (text_preview && preview_pages() > 1);
    }
    Task<void> read_preview_page(File &file, uint64_t page, bool from_end) {
        auto window = co_await read_window(file, page, preview_bytes, false);
        if (!window)
            co_return std::unexpected(window.error());
        auto text = std::string_view(window->data);
        if (!page && text.starts_with("\xef\xbb\xbf"))
            text.remove_prefix(3);
        lines.clear();
        if (!wire::valid_utf8(text_bytes(text))) {
            // A malformed byte should not hide the rest of a text file.
            std::string repaired;
            for (size_t i = 0; i < text.size();) {
                const auto b = uint8_t(text[i]);
                const size_t len = b < 128 ? 1 : b < 224 ? 2 : b < 240 ? 3 : 4;
                auto unit = text.substr(i, len);
                if (unit.size() == len && wire::valid_utf8(text_bytes(unit))) {
                    repaired += unit;
                    i += len;
                } else {
                    repaired += "�";
                    ++i;
                }
            }
            wrap(repaired);
        } else if (text.empty() && !preview_bytes)
            wrap("空文件");
        else
            wrap(text);
        text_preview = true;
        preview_page = page;
        line_offset = from_end ? std::max(0, int(lines.size()) - preview_rows()) : 0;
        co_return Result<void>{};
    }
    Task<void> change_preview_page(uint64_t page, bool from_end) {
        auto &p = panes[preview_side];
        auto file = p.archive ? co_await ctx->fs().open("member.tmp")
                              : co_await open(preview_side, p.child(title), OpenMode::read);
        if (!file)
            co_return std::unexpected(file.error());
        co_return co_await read_preview_page(*file, page, from_end);
    }
    void scroll_preview(int delta, bool jump = false) {
        if (!delta)
            return;
        const int last = std::max(0, int(lines.size()) - preview_rows());
        if (text_preview && jump) {
            auto target = delta > 0 ? preview_pages() - 1 : 0;
            if (target != preview_page) {
                run(change_preview_page(target, delta > 0));
                return;
            }
            line_offset = delta > 0 ? last : 0;
        } else if (text_preview && delta > 0 && line_offset == last && preview_page + 1 < preview_pages()) {
            run(change_preview_page(preview_page + 1, false));
            return;
        } else if (text_preview && delta < 0 && !line_offset && preview_page) {
            run(change_preview_page(preview_page - 1, true));
            return;
        } else {
            line_offset = std::clamp(line_offset + delta, 0, last);
        }
        refresh();
    }
    Task<void> preview(int s, int i, bool info, Action mode = Action::open_default) {
        viewer = mode;
        bool temporary = bool(panes[s].archive);
        preview_side = s;
        preview_index = i;
        showing_info = info;
        pending_info = false;
        auto r = co_await preview_body(s, i, info);
        if (temporary && !text_preview)
            (void)co_await ctx->fs().remove("member.tmp");
        if (pending_info) {
            showing_info = true;
            pending_info = false;
            r = co_await preview_body(s, i, true);
            if (temporary)
                (void)co_await ctx->fs().remove("member.tmp");
        }
        co_return r;
    }
    Task<void> preview_body(int s, int i, bool info) {
        const auto &item = panes[s].rows[i];
        const auto size = item.entry.info.size;
        title = item.entry.bytes;
        detail = std::string(styles[int(item.kind)].label) + "  ·  " +
                 (item.kind == Kind::folder ? "目录" : size_text(size));
        picture.reset();
        lines.clear();
        line_offset = 0;
        text_preview = false;
        screen = Screen::preview;
        refresh();
        if (info || item.kind == Kind::folder)
            co_return co_await properties(s, item);
        auto f = co_await readable(s, item);
        if (!f)
            co_return std::unexpected(f.error());
        if (viewer == Action::open_default && item.kind == Kind::image) {
            auto metrics = env.display().get();
            unsigned iw = std::clamp<unsigned>(metrics.width, 1, 768),
                     ih = std::clamp<unsigned>(metrics.height, 1, 768);
            auto img = co_await decode(std::move(*f), size, iw, ih);
            if (!img)
                co_return std::unexpected(img.error());
            const auto &shape = img->descriptor();
            detail +=
                "  ·  " + std::to_string(shape.source_width) + " × " + std::to_string(shape.source_height);
            picture.emplace(std::move(*img));
        } else if (viewer == Action::open_default && item.kind == Kind::package) {
            auto pkg = co_await read_package(*f, size);
            f->close();
            if (!pkg)
                co_return std::unexpected(pkg.error());
            wrap(pkg->title + "  " + pkg->version + "\n" + pkg->id + "\n包内文件  " +
                 std::to_string(pkg->files));
            if (!pkg->icon.empty()) {
                auto img = co_await icon_image(std::move(pkg->icon), false);
                if (img)
                    picture.emplace(std::move(*img));
            }
        } else {
            const bool text =
                viewer == Action::open_text || (viewer == Action::open_default && item.kind == Kind::text);
            if (text) {
                preview_bytes = size;
                co_return co_await read_preview_page(*f, 0, false);
            }
            Bytes bytes(std::min<uint64_t>(size, 256));
            if (auto r = read_exact(*f, bytes); !r)
                co_return r;
            char buf[40];
            size_t end = std::min<size_t>(bytes.size(), 256);
            for (size_t k = 0; k < end; k += 8) {
                snprintf(buf, sizeof(buf), "%04X   ", unsigned(k));
                std::string line = buf;
                for (size_t j = k; j < std::min(k + 8, end); ++j) {
                    snprintf(buf, sizeof(buf), "%02X ", unsigned(bytes[j]));
                    line += buf;
                }
                lines.push_back(std::move(line));
            }
            if (!end)
                wrap("空文件");
            if (size > end)
                wrap("仅预览前 " + std::to_string(end) + " 字节");
        }
        co_return Result<void>{};
    }

    void menu(bool create = false, bool places = false) {
        choices.clear();
        auto add = [&](Action a, const char *name) { choices.emplace_back(a, name); };
        auto sel = selected();
        auto &p = panes[active];
        panel = !create && !places && !sel.empty();
        if (create && p.archive) {
            status = "压缩包内为只读";
            refresh();
            return;
        }
        if (p.archive && !places && !create) {
            if (!panes[1 - active].archive && panes[1 - active].writable)
                add(sel.empty() ? Action::extract_all : Action::extract, sel.empty() ? "解压整个包到另一栏"
                                                                         : active    ? "解压 ←"
                                                                                     : "解压 →");
            if (sel.size() == 1) {
                add(Action::info, "属性");
                if (p.rows[sel.front()].kind == Kind::package)
                    add(Action::unpack_package, "解包到文件空间");
                if (p.rows[sel.front()].kind != Kind::folder)
                    add(Action::open_as, "打开方式");
            }
            if (sel.empty())
                add(Action::filter, "筛选文件名");
            if (choices.empty()) {
                status = "请先在另一栏打开可写目录";
                refresh();
                return;
            }
        } else if (create) {
            if (!p.root)
                add(Action::folder, "新建文件夹");
            if (p.writable)
                add(Action::file, "新建文件");
            if (choices.empty()) {
                status = "此目录为只读";
                refresh();
                return;
            }
        } else if (places) {
            add(Action::storage, "选择设备目录");
            add(Action::local, "文件空间");
            add(Action::bookmarks, "书签");
            add(Action::lan, "局域网传输");
            add(Action::exit_app, "退出");
        } else if (sel.empty()) {
            add(Action::storage, "选择设备目录");
            if (p.root)
                add(Action::local, "返回文件空间");
            if (!p.root)
                add(Action::folder, "新建文件夹");
            if (p.writable)
                add(Action::file, "新建文件");
            add(Action::filter, "筛选文件名");
            add(Action::refresh, "刷新目录");
        } else {
            auto &dest = panes[1 - active];
            const bool single = sel.size() == 1;
            const auto &item = p.rows[sel.front()];
            const bool folder =
                std::any_of(sel.begin(), sel.end(), [&](int i) { return p.rows[i].kind == Kind::folder; });
            const bool target_ok = !dest.archive && dest.writable;
            if (target_ok && (!folder || !dest.root)) {
                add(Action::copy, active ? "复制 ←" : "复制 →");
                if (!p.root)
                    add(Action::move, active ? "移动 ←" : "移动 →");
            }
            if (single && !p.root)
                add(Action::rename, "重命名");
            if (!p.root)
                add(Action::remove, "删除");
            if (p.writable)
                add(Action::pack, "压缩");
            if (single)
                add(Action::info, "属性");
            if (single && item.kind == Kind::archive && zip_name(item.entry.name()) && target_ok)
                add(Action::extract_zip, active ? "解压 ←" : "解压 →");
            if (single && item.kind != Kind::folder)
                add(Action::open_as, "打开方式");
            if (single && item.kind == Kind::package)
                add(Action::unpack_package, "解包到文件空间");
            if (single && item.kind == Kind::text)
                add(Action::edit_text, "文本编辑器");
            if (single)
                add(Action::bookmark,
                    bookmark_match(item_location(item)) == bookmarks.end() ? "添加书签" : "移除书签");
        }
        if (!create && !places && sel.empty()) {
            add(Action::search, "搜索子目录");
            add(Action::order_menu, "排序方式");
            if (!p.archive)
                add(Action::sync, "同步到另一栏");
        }
        if (choices.empty()) {
            status = "请在另一栏打开可写目录";
            refresh();
            return;
        }
        show(places ? Screen::drawer : Screen::menu);
    }
    void submit() {
        if (screen != Screen::edit || busy)
            return;
        auto value = input.get();
        (void)editor.hide_keyboard();
        editor_box.set(TextInputBox{{}, false, Font::body, ink});
        screen = Screen::list;
        if (edit_action == Action::find_text)
            run(find_window(std::move(value)));
        else if (edit_action == Action::jump_page)
            run(jump_window(std::move(value)));
        else if (edit_action == Action::search)
            run(search(active, std::move(value)));
        else
            run(edit_action == Action::pack ? pack(std::move(value)) : named(edit_action, std::move(value)));
    }
    void action(Action a) {
        screen = Screen::list;
        refresh();
        switch (a) {
        case Action::exit_app: {
            auto result = ctx->window().request_back();
            exit_requested = bool(result);
            if (!result)
                status = explain(result.error());
            break;
        }
        case Action::lan:
            show(Screen::share_choice);
            break;
        case Action::unpack_package:
            run(unpack_selected(active, selected().front()));
            break;
        case Action::order_menu:
            order_menu();
            break;
        case Action::set_order:
            break; // Handled with the selected menu index.
        case Action::bookmark:
            run(toggle_bookmark());
            break;
        case Action::bookmarks:
            bookmark_menu();
            break;
        case Action::go_bookmark:
            break;
        case Action::edit_text:
            run(start_document(active, selected().front()));
            break;
        case Action::open_as: {
            const auto &pane = panes[active];
            const auto &item = pane.rows[selected().front()];
            choices = {{Action::open_default, browsable_archive(pane, item) ? "浏览压缩包" : "内置预览"},
                       {Action::external_view, pane.root && !pane.archive ? "其他应用" : "导出并打开"},
                       {Action::open_text, "文本查看"},
                       {Action::open_hex, "十六进制编辑"},
                       {Action::edit_text, "文本编辑器"}};
            panel = true;
            show(Screen::menu);
            break;
        }
        case Action::external_view:
            if (panes[active].root && !panes[active].archive)
                run(external_view(active, selected().front()));
            else {
                confirm_action = a;
                show(Screen::confirm);
            }
            break;
        case Action::open_default:
            run(open_item(active, selected().front(), false));
            break;
        case Action::open_hex:
            run(start_document(active, selected().front(), true));
            break;
        case Action::open_text:
            run(preview(active, selected().front(), false, a));
            break;
        case Action::storage:
            run(choose(active));
            break;
        case Action::local:
            run(local(active));
            break;
        case Action::refresh:
            run(scan(active));
            break;
        case Action::sync:
            run(visit(1 - active, location(active)));
            break;
        case Action::extract:
        case Action::extract_all:
        case Action::extract_zip:
        case Action::copy:
        case Action::move:
        case Action::remove:
            confirm_action = a;
            show(Screen::confirm);
            break;
        case Action::info:
            run(preview(active, selected().front(), true));
            break;
        default:
            screen = Screen::edit;
            edit_action = a;
            input.set(a == Action::rename   ? panes[active].rows[selected().front()].entry.bytes
                      : a == Action::find_text ? doc.query
                      : a == Action::filter ? panes[active].filter
                                            : "");
            if (a == Action::pack) {
                auto sel = selected();
                auto stem = sel.size() == 1 ? panes[active].rows[sel.front()].entry.bytes : std::string("归档");
                auto dot = stem.rfind('.');
                if (sel.size() == 1 && panes[active].rows[sel.front()].kind != Kind::folder &&
                    dot != stem.npos && dot > 0)
                    stem.resize(dot);
                input.set(stem + ".zip");
            }
            sync_editor();
            break;
        }
    }
    void sync_editor() {
        if (screen == Screen::edit)
            editor_box.set(TextInputBox{{x0 + 10, y0 + page_header() + 4, w - 20, 34}, true, Font::body, ink});
    }
    int preview_start() const { return page_header() + (picture && !lines.empty() ? 65 : 25); }
    int preview_rows() const { return std::max(1, (bottom() - preview_start()) / 21); }
    bool preview_can_edit() const {
        return !showing_info &&
               (viewer == Action::open_text || panes[preview_side].rows[preview_index].kind == Kind::text);
    }
    void up() {
        auto &p = panes[active];
        if (p.archive) {
            auto &inside = p.archive->inside;
            if (inside.empty())
                p.archive.reset();
            else {
                auto i = inside.rfind('/');
                inside.resize(i == inside.npos ? 0 : i);
            }
            p.filter.clear();
            run(scan(active));
            return;
        }
        if (p.path.empty()) {
            menu(false, true);
            return;
        }
        auto slash = p.path.rfind('/');
        p.path.resize(slash == p.path.npos ? 0 : slash);
        p.filter.clear();
        run(scan(active));
    }
    void tap(int x, int y, bool held) {
        if (busy || exit_requested || x < 0 || y < 0 || x >= w || y >= h)
            return;
        if (screen == Screen::document || screen == Screen::discard || screen == Screen::save_confirm) {
            tap_document(x, y);
            return;
        }
        if (screen == Screen::share_choice) {
            if (x < 40 && y < page_header())
                (void)on_back();
            else if (y >= page_header() && y < page_header() + 2 * share_row())
                start_share((y - page_header()) / share_row());
            return;
        }
        if (screen == Screen::transfer) {
            if (x < 40 && y < page_header())
                close_transfer();
            else if (y < page_header() && x >= w - 40 && transfer->serving()) {
                want_awake = !want_awake;
                sync_transfer_awake();
                (void)ctx->window().toast(awake_requested ? "传输页保持亮屏" : "使用系统息屏时间");
                refresh();
            } else if (y < page_header() && x >= w - 80 && x < w - 40) {
                transfer->cancel_file();
                refresh();
            }
            return;
        }
        if (screen == Screen::drawer) {
            if (x >= drawer_width())
                (void)on_back();
            else {
                for (size_t i = 0; i < choices.size(); ++i) {
                    const int top = drawer_top(i);
                    if (y >= top && y < top + drawer_row()) {
                        action(choices[i].first);
                        break;
                    }
                }
            }
            return;
        }
        if (screen == Screen::menu) {
            int index = menu_hit(x, y);
            if (index >= 0)
                activate_choice(index, x >= popup_x() + popup_w() - 34);
            else if (menu_scrolls() && x >= popup_x() && x < popup_x() + popup_w() &&
                     y >= menu_y() + menu_height() - choice_h() && y < menu_y() + menu_height())
                scroll_menu(x < popup_x() + popup_w() / 2 ? -visible_choices() : visible_choices());
            else if (!panel || y < menu_y() || y >= menu_y() + menu_height() || x < popup_x() ||
                       x >= popup_x() + popup_w() ||
                       (y < menu_y() + panel_head() && x >= popup_x() + popup_w() - 42)) {
                release_held_item();
                screen = Screen::list;
                refresh();
            }
            return;
        }
        if (screen == Screen::results) {
            if (y < header_h) {
                if (x < 45)
                    (void)on_back();
            } else if (y >= bottom()) {
                int page = std::clamp(int(result_page) + (x < w / 2 ? -1 : 1), 0, result_pages() - 1);
                result_page = page;
                result_focus = -1;
                refresh();
            } else {
                unsigned row = (y - header_h) / row_h;
                if (row < unsigned(result_rows()))
                    open_result(result_page * result_rows() + row);
            }
            return;
        }
        if (screen == Screen::confirm) {
            auto dialog = confirm_bounds();
            if (!dialog.contains(x, y))
                confirm(false);
            else if (y >= dialog.y + dialog.height - confirm_footer())
                confirm(x >= w / 2);
            return;
        }
        if (screen == Screen::edit) {
            if (y < page_header() && x < 40)
                (void)on_back();
            else if (y < page_header() && x >= w - 40)
                submit();
            return;
        }
        if (screen == Screen::preview) {
            if (y < page_header() && x >= w - 40 && !showing_info) {
                run(preview(preview_side, preview_index, true));
                return;
            }
            if (y < page_header() && x >= w - 80 && preview_can_edit()) {
                run(start_document(preview_side, preview_index));
                return;
            }
            if (y < page_header()) {
                (void)on_back();
                return;
            }
            if (y >= bottom() && preview_can_scroll())
                scroll_preview((x < w / 2 ? -1 : 1) * preview_rows(), held);
            return;
        }
        if (y < list_top) {
            const int button = header_button_w();
            if (y >= header_h && single_pane)
                switch_pane(x >= w / 2);
            else if (x < button)
                menu(false, true);
            else if (x >= w - button)
                menu();
            else if (header_pager() && x >= w - 3 * button)
                turn_page(x >= w - 2 * button);
            else if (held)
                action(Action::filter);
            return;
        }
        if (y >= bottom()) {
            int k = std::min(4, x * 5 / w);
            auto sel = selected();
            auto &p = panes[active];
            if (!sel.empty()) {
                if (k == 0 || k == 1 || k == 2) {
                    auto kind = p.rows[sel.front()].kind;
                    for (auto &v : p.rows)
                        v.selected = k == 0 || (k == 1 ? !v.selected : v.kind == kind);
                    refresh();
                } else if (k == 3 && !panes[1 - active].archive && panes[1 - active].writable &&
                           (!panes[1 - active].root || std::none_of(sel.begin(), sel.end(), [&](int i) {
                               return p.rows[i].kind == Kind::folder;
                           })))
                    action(p.archive ? Action::extract : Action::copy);
                else
                    menu();
            } else if (k < 2)
                travel(k == 0 ? -1 : 1);
            else if (k == 2)
                menu(true);
            else if (k == 3 && held)
                action(Action::filter);
            else if (k == 3)
                run(visit(1 - active, location(active)));
            else
                up();
            return;
        }
        auto &p = panes[active];
        int row = (y - list_top + int(p.scroll.offset)) / row_h;
        int i = row - parent_rows(p);
        if (i < 0) {
            up();
            return;
        }
        if (i >= int(p.rows.size())) {
            if (i == int(p.rows.size()) && (p.more || p.page)) {
                auto bounds = pane_bounds(active);
                turn_page(p.more && (!p.page || x + x0 >= bounds.x + bounds.width / 2));
            }
            return;
        }
        activate_item(i, held);
    }
    bool header_pager() const {
        const auto &p = panes[active];
        return w >= 220 && (p.page || p.more) &&
               std::none_of(p.rows.begin(), p.rows.end(), [](const Item &item) { return item.selected; });
    }
    void turn_page(bool forward) {
        const auto &p = panes[active];
        if (forward && p.more)
            run(scan(active, p.page + 1, PageTurn::next));
        else if (!forward && p.page)
            run(scan(active, p.page - 1, PageTurn::previous));
    }
    Task<void> external_view(int s, int i, bool use_default = false) {
        auto &p = panes[s];
        const auto &item = p.rows[i];
        int target = s;
        const std::string leaf = item.entry.bytes;
        bool exported = false;
        if (p.archive || !p.root) {
            target = 1 - s;
            auto &dest = panes[target];
            if (!dest.root || dest.archive || !dest.writable) {
                if (auto ok = co_await choose(target, true); !ok)
                    co_return ok;
            }
            if (!dest.writable)
                co_return std::unexpected(Error::denied);
            Result<void> result;
            if (p.archive)
                result = co_await extract_one(target, *p.archive, join(p.archive->inside, leaf), leaf, false);
            else
                result = co_await copy_one(s, item, false);
            if (!result)
                co_return result;
            exported = true;
            if (auto ok = co_await scan(target); !ok)
                co_return ok;
        }
        auto &dest = panes[target];
        const auto path = dest.child(leaf);
        auto result = use_default ? co_await dest.root.open_default(path) : co_await dest.root.open_with(path);
        if (use_default && !result && result.error() == Error::unsupported)
            result = co_await dest.root.open_with(path);
        if (!result) {
            if (result.error() == Error::not_found)
                status = "未找到能打开此文件的应用";
            else if (result.error() == Error::unsupported)
                status = "系统未支持此文件的打开方式";
            else
                status = explain(result.error());
            if (exported)
                status += " · 副本已导出";
            (void)ctx->window().toast(status);
        }
        co_return Result<void>{};
    }
    static bool browsable_archive(const Pane &p, const Item &item) {
        return !p.archive && item.kind == Kind::archive && zip_name(item.entry.name());
    }
    Task<void> open_item(int s, int i, bool allow_external = true) {
        auto &p = panes[s];
        auto &item = p.rows[i];
        if (item.kind == Kind::folder) {
            if (p.archive)
                p.archive->inside = join(p.archive->inside, item.entry.name());
            else
                p.path = p.child(item.entry.name());
            p.filter.clear();
            co_return co_await scan(s);
        }
        if (browsable_archive(p, item))
            co_return co_await enter_archive(s, item);
        if (!allow_external || item.kind == Kind::package)
            co_return co_await preview(s, i, false);
        if (item.kind == Kind::image || item.kind == Kind::text) {
            auto result = co_await preview(s, i, false);
            if (result || (result.error() != Error::unsupported && result.error() != Error::protocol_error))
                co_return result;
            picture.reset();
            lines.clear();
        }
        if (p.root && !p.archive) {
            screen = Screen::list;
            co_return co_await external_view(s, i, true);
        }
        dispatch_index = i;
        confirm_action = Action::external_default;
        show(Screen::confirm);
        co_return Result<void>{};
    }
    void pointer(const CanvasPointer &e) {
        int x = e.x - x0, y = e.y - y0;
        if (busy) {
            if (search_running && e.action() == PointerPhase::down && x >= 0 && x < 45 && y >= 0 &&
                y < header_h)
                cancelled = true;
            if (screen == Screen::preview && !showing_info && e.action() == PointerPhase::down && y >= 0 &&
                y < page_header() && x >= w - 40 && x < w)
                pending_info = true;
            return;
        }
        uint64_t t = now();
        if (e.action() == PointerPhase::down) {
            if (!capture.try_capture(e))
                return;
            if (key_navigation) {
                key_navigation = false;
                repeat_key = 0;
                refresh();
            }
            if (screen == Screen::list && !status.empty()) {
                status.clear();
                refresh();
            }
            down_x = x;
            down_y = y;
            set_ticking(true);
            finger_side = active;
            if (screen == Screen::list && x >= 0 && x < w && y >= list_top && y < bottom()) {
                finger_side = pane_at(x);
                panes[finger_side].scroll.down(y, t);
                switch_pane(finger_side);
            }
            (void)press.update(e);
            return;
        }
        if (!capture.owns(e))
            return;
        auto &scroll = panes[finger_side].scroll;
        auto gesture = press.update(e);
        if (e.action() == PointerPhase::move) {
            if (screen == Screen::list && scroll.dragging) {
                int previous = int(scroll.offset);
                scroll.move(y, t);
                if (scroll.moved) {
                    last_motion = t;
                    if (int(scroll.offset) != previous)
                        refresh_pane(finger_side);
                }
            }
            return;
        }
        bool cancel = e.action() == PointerPhase::cancel;
        bool drag = scroll.up(y, t, cancel);
        capture.reset();
        if (cancel)
            return;
        if (screen == Screen::preview && std::abs(y - down_y) > 8) {
            scroll_preview((down_y - y) / 16);
            return;
        }
        if (screen == Screen::list && down_y >= list_top && down_y < bottom() && std::abs(x - down_x) > 30 &&
            std::abs(y - down_y) < 20) {
            auto &p = panes[active];
            int i = (down_y - list_top + int(p.scroll.offset)) / row_h - parent_rows(p);
            if (i >= 0 && i < int(p.rows.size()))
                p.rows[i].selected = !p.rows[i].selected;
            refresh();
            return;
        }
        if (!drag && (gesture == PressResult::tap || gesture == PressResult::long_press))
            tap(x, y, gesture == PressResult::long_press);
    }
    static void label(Commands &c, int x, int y, int width, int height, uint32_t color, std::string_view v,
                      uint8_t font = 1, uint8_t align = 0) {
        if (width > 0 && height > 0)
            c.text_box({x, y, width, height}, color, v, font, align, 1);
    }
#include "view.inc"
#include "controller.inc"
    auto view() {
        return Stack(
                   Canvas(canvas)
                       .on_pointer([this](const CanvasPointer &p) { pointer(p); })
                       .fill()
                       .fill_height(),
                   TextInput(input, editor).box(editor_box).max_bytes(180).single_line().on_submit([this] {
                       submit();
                   }),
                   TextInput(document_input, document_ime).box(document_box).max_bytes(3072).single_line(false))
            .fill()
            .fill_height();
    }
    Result<void> on_start(Context &context, std::span<const std::byte> config) {
        ctx = &context;
        return env.initialize(config);
    }
    void on_foreground(Context &context) {
        visible = true;
        if (transfer)
            transfer->resume();
        sync_transfer_awake();
        (void)context.window().fullscreen(WindowBarMode::hidden, WindowBarMode::hidden);
        refresh();
        if (!started) {
            started = true;
            run(initialize());
        }
    }
    unsigned tick_period = 0;
    void set_ticking(bool enabled) {
        unsigned period = enabled ? (transfer ? (transfer->has_peer() ? 8 : 250) : 16) : 0;
        if (ctx && period != tick_period && ctx->clock().set_period(period))
            tick_period = period;
    }
    void on_background(Context &) {
        visible = false;
        sync_transfer_awake();
        if (transfer && !transfer->pause_for_prompt())
            close_transfer();
        capture.reset();
        press.reset();
        controller.reset();
        repeat_key = 0;
        for (auto &p : panes) {
            p.scroll.dragging = false;
            p.scroll.velocity = 0;
        }
        set_ticking(false);
    }
    Result<bool> on_event(Context &, const Event &e) {
        pxa_event_t raw{e.service, e.opcode, e.token, reinterpret_cast<const uint8_t *>(e.payload.data()),
                        uint32_t(e.payload.size())};
        if (transfer) {
            const auto before = transfer->active_file();
            bool handled = transfer->event(raw);
            if (e.service == PXA_CLOCK_SERVICE && e.opcode == PXA_CLOCK_TICK)
                transfer->tick();
            if (transfer_revision != transfer->revision || before != transfer->active_file()) {
                sync_transfer_awake();
                transfer_revision = transfer->revision;
                refresh();
            }
            if (visible)
                set_ticking(true);
            if (handled)
                return true;
        } else if (media::Transfer::orphan(raw))
            return true;
        auto update = env.update(e);
        if (screen == Screen::document && e.service == 3)
            refresh();
        if (update && *update)
            refresh();
        if (visible && e.service == 4 && e.opcode == 0x8001) {
            uint64_t time = now();
            if (repeat_key && time >= repeat_at) {
                repeat_at = time + 95;
                if (!busy)
                    controller_action(repeat_key);
            }
            if (screen == Screen::list && !busy) {
                for (int side = 0; side < 2; ++side) {
                    if (!pane_visible(side))
                        continue;
                    auto &p = panes[side];
                    int previous = int(p.scroll.offset);
                    if (p.scroll.tick(time))
                        last_motion = time;
                    if (int(p.scroll.offset) != previous || scrollbar_visible(p, time) != p.bar_drawn)
                        refresh_pane(side);
                }
                if (capture.active() && e.payload.size() == 8 && press.advance(wire::get64(e.payload.data()))) {
                    tap(down_x, down_y, true);
                    capture.reset();
                    press.reset();
                    panes[finger_side].scroll.dragging = false;
                }
            }
            if (!busy && screen == Screen::document)
                capture_edit();
            if (dirty)
                draw();
            warm();
            if (!transfer && !capture.active() && !repeat_key && !dirty && !busy && !thumb_running &&
                time - last_motion > 240)
                set_ticking(false);
            return true;
        }
        return update;
    }
    BackAction on_back() {
        if (exit_requested) {
            exit_requested = false;
            return BackAction::close;
        }
        if (busy) {
            if (extracting || search_running || screen == Screen::document)
                cancelled = true;
            return BackAction::stay;
        }
        if (transfer) {
            close_transfer();
            return BackAction::stay;
        }
        if (screen == Screen::edit && (edit_action == Action::find_text || edit_action == Action::jump_page)) {
            (void)editor.hide_keyboard();
            editor_box.set(TextInputBox{});
            screen = Screen::document;
            refresh();
            return BackAction::stay;
        }
        if (screen == Screen::document) {
            document_back();
            return BackAction::stay;
        }
        if (screen == Screen::discard || screen == Screen::save_confirm) {
            screen = Screen::document;
            refresh();
            return BackAction::stay;
        }
        if (screen != Screen::list) {
            if (screen == Screen::results)
                hits.clear();
            if (screen == Screen::edit) {
                editor.hide_keyboard();
                editor_box.set(TextInputBox{{}, false, Font::body, ink});
            }
            if (screen == Screen::preview && text_preview && panes[preview_side].archive)
                run(ctx->fs().remove("member.tmp"));
            text_preview = false;
            release_held_item();
            screen = Screen::list;
            picture.reset();
            lines.clear();
            status.clear();
            refresh();
            return BackAction::stay;
        }
        auto &p = panes[active];
        if (!selected().empty()) {
            for (auto &i : p.rows)
                i.selected = false;
            refresh();
            return BackAction::stay;
        }
        if (!p.filter.empty()) {
            p.filter.clear();
            run(scan(active));
            return BackAction::stay;
        }
        if (p.archive || !p.path.empty()) {
            up();
            return BackAction::stay;
        }
        return BackAction::close;
    }
};
} // namespace
PXA_APPLICATION(Manager)
