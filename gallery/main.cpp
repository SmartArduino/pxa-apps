// SPDX-License-Identifier: MIT
#include "../common/media/chrome.hpp"
#include <pxa/app.hpp>
#include <pxa/canvas.hpp>
#include <pxa/ui_environment.hpp>
#include <pxa/ui_layout.hpp>
#include <pxa_file_view.h>
#include <pxa_image_decode.h>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace {
using namespace pxa::ui;
constexpr unsigned slots = 6;
constexpr char grant_key[] = "gallery.directory";
constexpr auto folder_mode = pxa::OpenMode::read | pxa::OpenMode::directory;
constexpr uint32_t paper = 0xf9f7f2ff, ink = 0x192e3aff, muted = 0x526570ff, tile = 0xe8e9e3ff;

bool picture(std::string_view name) {
    const auto dot = name.rfind('.');
    if (dot == name.npos || name.size() - dot > 5)
        return false;
    std::string suffix(name.substr(dot));
    for (char &ch : suffix)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return suffix == ".jpg" || suffix == ".jpeg" || suffix == ".png";
}

// A system VIEW event transfers one already-open, read-only file to the app.
struct ReceivedFile {
    pxa::Transport &transport;
    pxa::Resource<pxa::FileTag> file;
    pxa::ReadableResource readable() const { return {&transport, file.handle(), PXA_IMAGE_SOURCE_FILE}; }
};

struct Gallery {
    struct Item {
        pxa::DirectoryEntry entry;
        std::optional<pxa::Asset> thumbnail;
        bool attempted = false;
        bool directory() const { return entry.info.kind == pxa::FileKind::directory; }
    };
    pxa::Context *ctx = nullptr;
    Environment<> env;
    CanvasRef canvas;
    struct Contact {
        PointerCapture capture;
        int x = 0, y = 0;
    };
    std::array<Contact, 2> contacts;
    float zoom = 1.f, pan_x = 0.f, pan_y = 0.f;
    float start_distance = 0.f, start_zoom = 1.f, anchor_x = 0.f, anchor_y = 0.f;
    int surface_w = 0, surface_h = 0;
    bool multi_touch = false;
    pxa::Permission permission;
    pxa::Directory root, reader;
    pxa::File folder;
    std::array<std::byte, 16> grant{};
    std::array<Item, slots + 1> entries{};
    std::optional<pxa::Asset> image;
    std::string path, title, message, photo_error;
    unsigned count = 0, page = 0, list_epoch = 0, photo_epoch = 0;
    int left = 0, top = 0, width = 240, height = 240, down_x = 0, down_y = 0, selected = -1;
    bool active = false, tried_restore = false, busy = false, thumbnails_running = false;
    bool viewing = false, external = false, chrome = false, fill_photo = false;

    unsigned visible() const { return std::min(count, slots); }
    std::string child_path(std::string_view name) const {
        return path.empty() ? std::string(name) : path + "/" + std::string(name);
    }
    int columns() const { return width >= height ? 3 : 2; }
    CanvasRegion cell(unsigned i) const {
        const int cols = columns(), rows = slots / cols;
        int w = (width - 16 - 5 * (cols - 1)) / cols, h = (height - 86 - 5 * (rows - 1)) / rows;
        return {8 + int(i % cols) * (w + 5), 43 + int(i / cols) * (h + 5), w, std::max(28, h)};
    }
    void reset_view() {
        zoom = 1.f;
        pan_x = pan_y = 0.f;
    }
    void reset_contacts() {
        for (auto &c : contacts) c.capture.reset();
        multi_touch = false;
    }
    void update_pinch() {
        const auto &[a, b] = contacts;
        float distance = std::hypot(float(a.x - b.x), float(a.y - b.y));
        float cx = (a.x + b.x - surface_w) * .5f;
        float cy = (a.y + b.y - surface_h) * .5f;
        if (start_distance == 0.f) {
            if (distance < 2.f) return;
            start_distance = distance;
            start_zoom = zoom;
            anchor_x = (cx - pan_x) / zoom;
            anchor_y = (cy - pan_y) / zoom;
            return;
        }
        // Pointer reports arrive separately. Use the original separation and
        // image anchor so a clamped intermediate report cannot shift the result.
        zoom = std::clamp(start_zoom * (distance / start_distance), 1.f, 4.f);
        pan_x = cx - anchor_x * zoom;
        pan_y = cy - anchor_y * zoom;
    }
    CanvasRegion photo_box() {
        const auto &d = image->descriptor();
        float sx = float(surface_w) / d.width, sy = float(surface_h) / d.height;
        float scale = (fill_photo ? std::max(sx, sy) : std::min(sx, sy)) * zoom;
        int w = std::max(1, int(std::lround(d.width * scale)));
        int h = std::max(1, int(std::lround(d.height * scale)));
        float limit_x = std::max(0, w - surface_w) * .5f, limit_y = std::max(0, h - surface_h) * .5f;
        pan_x = std::clamp(pan_x, -limit_x, limit_x);
        pan_y = std::clamp(pan_y, -limit_y, limit_y);
        return {int(std::lround((surface_w - w) * .5f + pan_x)),
                int(std::lround((surface_h - h) * .5f + pan_y)), w, h};
    }
    void draw() {
        if (!active || !canvas.mounted())
            return;
        const auto metrics = env.display().get();
        const auto safe = safe_rectangle(metrics);
        const auto dp = [&](int px) { return int((int64_t(px) * 65536 + metrics.density_q16 - 1) / metrics.density_q16); };
        left = dp(safe.x);
        top = dp(safe.y);
        const int full_w = dp(metrics.width), full_h = dp(metrics.height);
        surface_w = full_w;
        surface_h = full_h;
        width = std::max(1, dp(safe.width));
        height = std::max(1, dp(safe.height));
        if (width < 90 || height < 120)
            return;
        CanvasCommands<3200> c;
        c.rect(0, 0, full_w, full_h, viewing ? 0x10171bff : paper);
        auto label = [&](CanvasRegion box, uint32_t color, std::string_view text, uint8_t font, uint8_t align = 0) {
            c.clip(box);
            c.text_box(box, color, text, font, align, 1);
            c.pop_clip();
        };
        if (viewing) {
            if (image)
                c.image(photo_box(), *image, ImageFit::stretch);
            else
                c.text_box({8, 40, width - 16, height - 80}, paper,
                           photo_error.empty() ? "正在打开图片…" : photo_error, 1, 1);
            if (chrome) {
                c.rect(0, 0, full_w, top + 38, 0x192e3aef);
                media::draw_toolbar_icon(c, media::ToolbarIcon::back, left + 23, top + 19, paper);
                label({left + 49, top, width - 98, 38}, paper, title, 1);
                media::draw_toolbar_icon(c, fill_photo ? media::ToolbarIcon::contain : media::ToolbarIcon::expand,
                                         left + width - 24, top + 19, paper);
            }
        } else {
            const auto slash = path.rfind('/');
            label({left + 9, top + 2, width - 67, 36}, ink, path.empty() ? "图库" : path.substr(slash + 1),
                       2);
            c.rect(left + width - 52, top + 4, 44, 34, ink, 9);
            media::draw_toolbar_icon(c, media::ToolbarIcon::folder, left + width - 30, top + 21, paper);
            if (!count)
                c.text_box({left + 10, top + 41, width - 20, height - 82}, muted,
                           busy               ? "正在读取…"
                           : !message.empty() ? message
                           : root             ? "目录中没有图片"
                                              : "选择 SD 卡上的图片目录",
                           1, 1);
            for (unsigned i = 0; i < visible(); ++i) {
                auto box = cell(i);
                box.x += left;
                box.y += top;
                const auto &item = entries[i];
                c.rect(box.x, box.y, box.width, box.height, tile, 5);
                CanvasRegion preview{box.x + 2, box.y + 2, box.width - 4, box.height - 25};
                if (item.thumbnail)
                    c.image(preview, *item.thumbnail, ImageFit::cover);
                else
                    media::draw_toolbar_icon(
                        c, item.directory() ? media::ToolbarIcon::folder : media::ToolbarIcon::landscape,
                        preview.x + preview.width / 2, preview.y + preview.height / 2, muted);
                label({box.x + 4, box.y + box.height - 23, box.width - 8, 22}, ink, item.entry.name(), 0, 1);
            }
            if (!path.empty())
                media::draw_toolbar_icon(c, media::ToolbarIcon::back, left + 30, top + height - 20, ink);
            if (page)
                media::draw_toolbar_icon(c, media::ToolbarIcon::previous, left + width / 2, top + height - 20,
                                         ink);
            if (count > slots)
                media::draw_toolbar_icon(c, media::ToolbarIcon::next, left + width - 32, top + height - 20, ink);
        }
        (void)canvas.present(c);
    }
    pxa::Task<void> select_root(bool restore) {
        if (restore) {
            auto stored = co_await ctx->storage().get(grant_key, grant);
            if (!stored || *stored != grant.size())
                co_return pxa::Result<void>{};
        }
        if (!permission) {
            auto permitted = co_await ctx->permissions().acquire("fs.user-directory", "read");
            if (!permitted)
                co_return std::unexpected(permitted.error());
            permission = std::move(*permitted);
        }
        if (restore) {
            auto opened = co_await ctx->fs().open_grant(permission, grant);
            if (!opened)
                co_return std::unexpected(opened.error());
            root = std::move(*opened);
        } else {
            auto chosen = co_await ctx->fs().request_directory(permission, "选择图片目录");
            if (!chosen)
                co_return std::unexpected(chosen.error());
            grant = chosen->id;
            root = std::move(chosen->root);
            (void)co_await ctx->storage().set(grant_key, grant);
        }
        path.clear();
        co_return co_await read_page(0, true);
    }
    pxa::Task<void> read_page(unsigned target, bool rewind) {
        if (rewind) {
            reader.close();
            folder.close();
            entries = {};
            count = 0;
            page = 0;
            if (path.empty()) {
                auto opened = co_await ctx->fs().open_grant(permission, grant);
                if (!opened)
                    co_return std::unexpected(opened.error());
                reader = std::move(*opened);
            } else {
                auto opened = co_await root.open(path, folder_mode);
                if (!opened)
                    co_return std::unexpected(opened.error());
                folder = std::move(*opened);
            }
        }
        for (;;) {
            if (count > slots) {
                auto first = std::move(entries[slots]);
                entries = {};
                entries[0] = std::move(first);
                count = 1;
                ++page;
            }
            while (count < entries.size()) {
                auto next = path.empty() ? co_await reader.next() : co_await folder.next();
                if (!next)
                    co_return std::unexpected(next.error());
                if (!*next)
                    break;
                auto &entry = **next;
                if (entry.info.kind == pxa::FileKind::directory || picture(entry.name()))
                    entries[count++].entry = std::move(entry);
            }
            if (page >= target || count <= slots)
                break;
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> finish_list(pxa::Task<void> work) {
        auto result = co_await std::move(work);
        busy = false;
        if (!result)
            message = "无法读取目录，请重新选择";
        draw();
        start_thumbnails();
        co_return pxa::Result<void>{};
    }
    void list(pxa::Task<void> work) {
        ++list_epoch;
        busy = true;
        message.clear();
        draw();
        if (!ctx->tasks().start(finish_list(std::move(work)))) {
            busy = false;
            message = "无法读取目录";
            draw();
        }
    }
    pxa::ImageDecodeOptions options(uint64_t bytes, bool small) {
        const auto metrics = env.display().get();
        const uint16_t w = small ? 112 : std::clamp<int>(metrics.width, 1, 2048);
        const uint16_t h = small ? 112 : std::clamp<int>(metrics.height, 1, 2048);
        return {w, h, std::min(1048576u, uint32_t(w) * h), uint32_t(bytes),
                pxa::ImageFormats::jpeg | pxa::ImageFormats::png};
    }
    static bool decodable(uint64_t bytes) { return bytes && bytes <= PXA_IMAGE_ENCODED_MAX_BYTES; }

    pxa::Task<void> thumbnails() {
        while (active && !viewing && !busy) {
            unsigned i = 0;
            while (i < visible() && (entries[i].attempted || entries[i].directory()))
                ++i;
            if (i == visible())
                break;
            const auto version = list_epoch;
            auto &item = entries[i];
            item.attempted = true;
            const auto size = item.entry.info.size;
            if (!decodable(size))
                continue;
            auto file = co_await root.open(child_path(item.entry.name()), pxa::OpenMode::read);
            if (version != list_epoch)
                continue;
            if (viewing || !active) {
                item.attempted = false;
                continue;
            }
            if (!file)
                continue;
            auto thumb = co_await ctx->assets().decode_image(std::move(*file), options(size, true));
            if (thumb && version == list_epoch) {
                entries[i].thumbnail.emplace(std::move(*thumb));
                if (!viewing)
                    draw();
            }
        }
        thumbnails_running = false;
        co_return pxa::Result<void>{};
    }
    void start_thumbnails() {
        if (thumbnails_running || busy || viewing || !active || !count)
            return;
        thumbnails_running = true;
        if (!ctx->tasks().start(thumbnails()))
            thumbnails_running = false;
    }
    void begin_photo(std::string name, int index) {
        ++photo_epoch;
        if (!viewing && active)
            (void)ctx->window().fullscreen();
        viewing = true;
        chrome = fill_photo = false;
        reset_view();
        reset_contacts();
        external = index < 0;
        selected = index;
        title = std::move(name);
        photo_error.clear();
        image.reset();
        draw();
    }
    template <class Source> pxa::Task<void> decode(Source source, uint64_t size, unsigned version) {
        if (!decodable(size)) {
            if (version == photo_epoch) {
                photo_error = "文件为空或超过 16 MiB";
                draw();
            }
            co_return pxa::Result<void>{};
        }
        auto decoded = co_await ctx->assets().decode_image(std::move(source), options(size, false));
        if (version == photo_epoch) {
            if (decoded)
                image.emplace(std::move(*decoded));
            else
                photo_error = "此图片无法解码";
            draw();
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> open_photo(std::string filename, uint64_t size, unsigned version) {
        auto file = co_await root.open(filename, pxa::OpenMode::read);
        if (version != photo_epoch)
            co_return pxa::Result<void>{};
        if (!file) {
            photo_error = "无法读取图片";
            draw();
            co_return pxa::Result<void>{};
        }
        co_return co_await decode(std::move(*file), size, version);
    }
    void show(unsigned i) {
        const auto &item = entries[i];
        begin_photo(item.entry.bytes, int(i));
        if (!ctx->tasks().start(open_photo(child_path(title), item.entry.info.size, photo_epoch))) {
            photo_error = "图片打开失败";
            draw();
        }
    }
    void tap(int x, int y) {
        x -= left;
        y -= top;
        if (viewing) {
            if (chrome && y >= 0 && y < 38 && x >= width - 48) {
                fill_photo = !fill_photo;
                reset_view();
                chrome = false;
                draw();
            } else if (chrome && x >= 0 && x < 48 && y >= 0 && y < 38) {
                (void)ctx->window().request_back();
            } else {
                chrome = !chrome;
                draw();
            }
        } else if (!busy) {
            if (y < 40 && x >= width - 55)
                list(select_root(false));
            else if (y >= height - 38) {
                if (x < 72 && !path.empty())
                    (void)on_back();
                else if (x >= width - 80 && count > slots)
                    list(read_page(page + 1, false));
                else if (page && std::abs(x - width / 2) < 45)
                    list(read_page(page - 1, true));
            } else
                for (unsigned i = 0; i < visible(); ++i) {
                    auto box = cell(i);
                    if (x < box.x || x >= box.x + box.width || y < box.y || y >= box.y + box.height)
                        continue;
                    if (entries[i].directory()) {
                        path = child_path(entries[i].entry.name());
                        list(read_page(0, true));
                    } else
                        show(i);
                    break;
                }
        }
    }
    void touched(const CanvasPointer &p) {
        if (p.action() == PointerPhase::down) {
            for (auto &c : contacts) {
                if (!c.capture.try_capture(p)) continue;
                c.x = p.x;
                c.y = p.y;
                if (contacts[0].capture.active() && contacts[1].capture.active()) {
                    multi_touch = true;
                    start_distance = 0.f;
                    if (viewing && image) update_pinch();
                } else {
                    down_x = p.x;
                    down_y = p.y;
                }
                break;
            }
            return;
        }
        auto it = std::find_if(contacts.begin(), contacts.end(), [&](const Contact &c) { return c.capture.owns(p); });
        if (it == contacts.end()) return;
        auto &finger = *it;
        auto &other = &finger == &contacts[0] ? contacts[1] : contacts[0];
        if (p.action() == PointerPhase::move || p.action() == PointerPhase::up) {
            int dx = p.x - finger.x, dy = p.y - finger.y;
            finger.x = p.x;
            finger.y = p.y;
            if ((dx || dy) && viewing && image && (multi_touch || zoom > 1.f)) {
                auto before = photo_box();
                if (other.capture.active()) {
                    update_pinch();
                } else {
                    pan_x += dx;
                    pan_y += dy;
                }
                if (photo_box() != before) draw();
            }
        }
        if (!p.ended()) return;
        (void)finger.capture.release(p);
        if (multi_touch) {
            multi_touch = other.capture.active();
            return;
        }
        if (p.action() != PointerPhase::up) return;
        const int dx = p.x - down_x, dy = p.y - down_y;
        if (viewing && !external && zoom == 1.f && std::abs(dx) > 38 && std::abs(dx) > 2 * std::abs(dy)) {
            const int step = dx < 0 ? 1 : -1;
            for (int i = selected + step; i >= 0 && i < int(visible()); i += step)
                if (!entries[i].directory()) {
                    show(i);
                    break;
                }
        } else if (std::abs(dx) < 14 && std::abs(dy) < 14)
            tap(p.x, p.y);
    }
    auto view() {
        return Canvas(canvas)
            .on_pointer([this](const CanvasPointer &p) { touched(p); })
            .background(paper)
            .fill()
            .fill_height();
    }
    pxa::Result<void> on_start(pxa::Context &context, std::span<const std::byte> config) {
        ctx = &context;
        return env.initialize(config);
    }
    void on_foreground(pxa::Context &) {
        active = true;
        if (viewing)
            (void)ctx->window().fullscreen();
        else
            media::tint_system_bars(paper, false);
        draw();
        if (!tried_restore && !viewing) {
            tried_restore = true;
            list(select_root(true));
        } else
            start_thumbnails();
    }
    void on_background(pxa::Context &) {
        active = false;
        reset_contacts();
    }
    pxa::Result<bool> on_event(pxa::Context &, const pxa::Event &e) {
        pxa_event_t raw{e.service, e.opcode, e.token, reinterpret_cast<const uint8_t *>(e.payload.data()),
                        uint32_t(e.payload.size())};
        pxa_file_view_t view{};
        if (pxa_file_view_parse(&raw, &view)) {
            if (view.file.status) {
                begin_photo("图片", -1);
                photo_error = "无法读取图片";
                draw();
                return true;
            }
            ReceivedFile file{ctx->transport(), {ctx->transport(), view.file.handle}};
            begin_photo(std::string(view.name, view.name_size), -1);
            if (!ctx->tasks().start(decode(std::move(file), view.file.size, photo_epoch))) {
                photo_error = "图片打开失败";
                draw();
            }
            return true;
        }
        auto updated = env.update(e);
        if (updated && *updated)
            draw();
        return updated;
    }
    pxa::BackAction on_back() {
        if (viewing) {
            ++photo_epoch;
            viewing = false;
            reset_contacts();
            image.reset();
            if (external)
                return pxa::BackAction::close;
            media::tint_system_bars(paper, false);
            draw();
            start_thumbnails();
            return pxa::BackAction::stay;
        }
        if (busy)
            return pxa::BackAction::stay;
        if (!path.empty()) {
            const auto slash = path.rfind('/');
            path.resize(slash == path.npos ? 0 : slash);
            list(read_page(0, true));
            return pxa::BackAction::stay;
        }
        return pxa::BackAction::close;
    }
};
} // namespace
PXA_APPLICATION(Gallery)
