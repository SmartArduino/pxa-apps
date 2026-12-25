#include <pxa/app.hpp>
#include <pxa/events.hpp>
#include <pxa/startup.hpp>
#include <pxa/ui_display.hpp>
#include <cstdio>
#include "view.hpp"
#include <harbour3d/orbit_gesture.hpp>
#include <harbour3d/frame_pacing.hpp>
#include "pages.hpp"
#include "hud.hpp"

namespace bay {
struct Game {
    static constexpr pxa::game::LoopOptions loop_options{33333, 33, 5};
    static constexpr auto key = "bay-v2";
    pxa::Context *ctx = nullptr;
    pxa::ui::DisplayMetrics screen{};
    std::optional<pxa::game::Renderer> renderer;
    alignas(8) pxa::game::DrawBuffer<49152> buffer;
    Tank tank;
    View view;
    Materials mat;
    Tank::Save pending{};
    bool loaded = false, resized = false, writing = false, queued = false, writable = true, starting = false;
    uint32_t epoch = 0;
    float elapsed = 0, lastSave = 0, base = 0, foodSaveAt = 0;
    int counter = 0, quality = 1;
    harbour3d::OrbitGesture gesture;
    harbour3d::FramePacing pacing;
    uint32_t utc() const { return epoch ? epoch + uint32_t(elapsed - base) : 0; }
    void info(const char *s, bool error = false) {
        (void)ctx->log().write(error ? pxa::LogLevel::error : pxa::LogLevel::info, s);
    }
    pxa::Task<void> writeSave() {
        while (queued) {
            queued = false;
            if (!(co_await ctx->storage().set(key, pending))) {
                view.say(U"保存失败");
                info("bay save failed", true);
                break;
            }
        }
        writing = false;
        co_return pxa::Result<void>{};
    }
    void save() {
        if (!loaded || !writable)
            return;
        lastSave = elapsed;
        foodSaveAt = 0;
        pending = tank.snapshot(utc());
        queued = true;
        if (!writing) {
            writing = true;
            if (!ctx->tasks().start(writeSave())) {
                writing = false;
                view.say(U"保存失败");
            }
        }
    }
    pxa::Task<void> sync() {
        if (auto wall = co_await ctx->clock().wall_time()) {
            auto t = std::chrono::duration_cast<std::chrono::seconds>(wall->utc.time_since_epoch()).count();
            if (t > 0 && t < UINT32_MAX) {
                if (loaded && epoch && t > utc())
                    tank.grow(float(std::min<uint32_t>(uint32_t(t) - utc(), 86400)));
                epoch = uint32_t(t);
                base = elapsed;
            }
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> assets(pxa::game::Renderer &r) {
        auto buf = buffer.bytes();
        view.waveReady = false;
        if (!Materials::patterns(r, buf))
            co_return std::unexpected(pxa::Error::resource_limit);
        auto data = buf.subspan(pxa::game::Upload::header_bytes);
        uint32_t offset = 0;
        for (int i = -1; i < int(std::size(pages)); i++) {
            const auto page = i < 0 ? Page{-1, 0, 0} : pages[i];
            const unsigned length = i < 0 ? mat.rgb.size() : page.width * page.height;
            for (unsigned n = 0, retries = 0; n < length;) {
                auto rd = co_await ctx->assets().read("assets/garden.bin", offset,
                                                      data.subspan(n, std::min(4064u, length - n)));
                if (!rd && rd.error() == pxa::Error::would_block && retries++ < 3) {
                    if (auto y = co_await ctx->clock().yield(); !y)
                        co_return std::unexpected(y.error());
                    continue;
                }
                retries = 0;
                if (!rd || !rd->bytes)
                    co_return std::unexpected(rd ? pxa::Error::protocol_error : rd.error());
                offset += rd->bytes;
                n += rd->bytes;
            }
            if (i < 0) {
                std::memcpy(mat.rgb.data(), data.data(), length);
                mat.sun = -1;
                if (!mat.light(r, buf, tank.time))
                    co_return std::unexpected(pxa::Error::resource_limit);
            } else if (page.slot >= 16 && page.slot <= 19) {
                if (!Hud{view.unit}.prepare(r, buf, page.slot))
                    co_return std::unexpected(pxa::Error::resource_limit);
            } else {
                auto ok = pxa::game::Upload(r, buf).texture({uint8_t(page.slot)}, page.width, page.height,
                                                            data.first(length));
                if (!ok)
                    co_return std::unexpected(ok.error());
            }
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> start() {
        starting = true;
        if (!loaded) {
            if (auto m = co_await ctx->window().snapshot(true))
                on_window_changed(*m);
            (void)co_await sync();
            auto got = co_await ctx->storage().get(key, pending);
            bool restored = got && *got == pending.size() && tank.restore(pending, utc());
            writable = restored || (!got && got.error() == pxa::Error::not_found);
            if (!restored)
                tank.stock();
            else
                info("bay restored");
            if (!writable) {
                info("bay save unavailable", true);
                view.say(U"保存失败");
            }
            loaded = true;
        }
        for (; quality <= 4; quality *= 2) {
            resized = false;
            int w = screen.width, h = screen.height;
            pxa::game::RenderOptions o;
            o.width = (w + quality - 1) / quality;
            o.height = (h + quality - 1) / quality;
            o.direct_scanout = true;
            o.max_draw_bytes = 49152;
            view.w = o.width;
            view.h = o.height;
            // Keep one completed frame available while the display scans out.
            o.buffers = view.ordered() ? 3 : 2;
            o.scratch = view.ordered() ? pxa::game::Scratch::none : pxa::game::Scratch::depth16;
            auto t = co_await ctx->game().create(o);
            if (!t && o.buffers == 3) {
                o.buffers = 2;
                if (auto fallback = co_await ctx->game().create(o))
                    t.emplace(std::move(*fallback));
            }
            if (!t)
                continue;
            view.fastWater = view.ordered();
            auto safe = screen.safe;
            int radius = *std::max_element(screen.corners.begin(), screen.corners.end());
            view.layout(o.width, o.height, std::max(safe.top, safe.bottom) / quality, radius / quality,
                        screen.shape == 2);
            auto ok = co_await assets(*t);
            if (!ok) {
                char msg[80];
                std::snprintf(msg, sizeof msg, "bay textures error=%d", int(ok.error()));
                info(msg, true);
                if (ok.error() != pxa::Error::resource_limit)
                    break;
                continue;
            }
            char msg[100];
            std::snprintf(msg, sizeof msg, "bay ready screen=%dx%d render=%dx%d fish=%d plants=%d pets=%d", w,
                          h, view.w, view.h, tank.school.count, tank.green, tank.other);
            info(msg);
            renderer.emplace(std::move(*t));
            pacing = {};
            counter = 0;
            starting = false;
            draw();
            co_return pxa::Result<void>{};
        }
        starting = false;
        info("bay renderer failed", true);
        co_return std::unexpected(pxa::Error::resource_limit);
    }
    pxa::Result<void> on_start(pxa::Context &c, std::span<const std::byte> cfg) {
        ctx = &c;
        if (auto display = pxa::ui::decode_start_display(cfg))
            screen = *display;
        // Keep the physical viewport. On tall tanks narrow the shoal, leaving the HUD at 1:1.
        auto fs = c.window().fullscreen(pxa::WindowBarMode::hidden, pxa::WindowBarMode::hidden);
        if (!fs)
            return fs;
        return c.tasks().start(start());
    }
    void on_window_changed(const pxa::WindowMetrics &m) {
        if (m.pixel_width && m.pixel_height &&
            (m.pixel_width != screen.width || m.pixel_height != screen.height)) {
            screen.width = m.pixel_width;
            screen.height = m.pixel_height;
            gesture.reset();
            resized = true;
        }
    }
    void draw() {
        if (!renderer || !ctx->foreground() || resized)
            return;
        if (!mat.light(*renderer, buffer.bytes(), view.wild ? 320.f : tank.time)) {
            info("bay light upload failed", true);
            return;
        }
        view.prepareWave(*renderer, buffer.bytes());
        auto f = renderer->frame(buffer);
        view.draw(f, tank);
        auto ok = f.submit();
        if (!ok && ok.error() != pxa::Error::would_block) {
            char msg[100];
            std::snprintf(msg, sizeof msg, "bay submit error=%d size=%u", int(ok.error()),
                          unsigned(f.bytes_used()));
            info(msg, true);
        }
        if (++counter == 12 || counter % 60 == 0)
            if (auto t = renderer->telemetry()) {
                pacing.observe(*t);
                view.fastWater =
                    t->last_host_raster_us > 36000 || (view.fastWater && t->last_host_raster_us > 19000);
                char msg[196];
                std::snprintf(msg, sizeof msg,
                              "bay frames=%u visible=%u rejected=%u raster_us=%u bytes=%u fish=%d plants=%d "
                              "pets=%d eaten=%d dropped=%u paced=%d",
                              unsigned(t->submitted_frames), unsigned(t->visible_frames), t->rejected_lists,
                              t->last_host_raster_us, t->last_draw_list_bytes, tank.school.count, tank.green,
                              tank.other, tank.school.eaten, unsigned(t->dropped_frames), int(pacing.active()));
                info(msg);
            }
    }
    void on_frame(pxa::Context &, const pxa::game::FrameTick &tick) {
        if (!renderer || starting || !ctx->foreground())
            return;
        if (resized) {
            renderer.reset();
            quality = 1;
            if (!ctx->tasks().start(start()))
                info("bay resize failed", true);
            return;
        }
        float sec = std::min(5.f, tick.frame_delta_us * .000001f);
        int births = tank.births, green = tank.green;
        elapsed += sec;
        view.now += sec;
        tank.grow(sec);
        if (tank.births != births || green != tank.green) {
            if (!view.wild) {
                view.say(green != tank.green ? U"水草分株" : U"新生幼体");
                if (green != tank.green) {
                    auto q = view.location(tank, 1, green);
                    view.flash(q.x, q.y);
                }
            }
            save();
        }
        int bites = tank.school.eaten;
        for (int i = 0; i < tick.simulation_steps; i++) {
            tank.step(1.f / 30);
            if (view.wild)
                view.creek.step(1.f / 30);
        }
        if (bites != tank.school.eaten)
            foodSaveAt = elapsed + .5f;
        if (view.settle(tank) || (foodSaveAt > 0 && elapsed >= foodSaveAt) || elapsed - lastSave > 30)
            save();
        if (pacing.active()) {
            if (auto t = renderer->telemetry(); t && !pacing.ready(*t, tick.timestamp_us))
                return;
        }
        draw();
    }
    void on_pointer(pxa::Context &, const pxa::input::Pointer &e) {
        if (!renderer || resized)
            return;
        pacing.interact();
        float x = float(pxa::ui::canvas_to_surface_coordinate(e.x, screen)) * view.w / screen.width;
        float y = float(pxa::ui::canvas_to_surface_coordinate(e.y, screen)) * view.h / screen.height;
        auto g = gesture.update(e, x, y, 7 * view.unit, view.hide || y < view.dock - 25 * view.unit);
        if (!view.wild) {
            if (g.dx != 0 || g.dy != 0)
                view.orbit(view.yaw, view.pitch, g.dx, g.dy);
            if (g.ratio != 1)
                view.setZoom(view.zoom * g.ratio);
        }
        if (g.tap) {
            bool hidden = view.hide;
            if (view.tap(tank, x, y))
                save();
            if (hidden != view.hide)
                (void)ctx->window().keep_screen_on(view.hide);
        }
    }
    void on_background(pxa::Context &) {
        pacing.interact();
        gesture.reset();
        if (view.hide)
            (void)ctx->window().keep_screen_on(false);
        save();
    }
    void on_foreground(pxa::Context &c) {
        (void)c.window().fullscreen(pxa::WindowBarMode::hidden, pxa::WindowBarMode::hidden);
        if (view.hide)
            (void)c.window().keep_screen_on(true);
        if (loaded && !starting)
            (void)c.tasks().start(sync());
        draw();
    }
};
} // namespace bay
PXA_APPLICATION(bay::Game)
