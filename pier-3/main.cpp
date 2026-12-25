#include <pxa/app.hpp>
#include <pxa/events.hpp>
#include <pxa/startup.hpp>
#include <pxa/ui_display.hpp>
#include <cstdio>
#include "scene.hpp"
#include "district.hpp"
#include "street_tiles.hpp"
#include "foley.hpp"
#include "touch.hpp"
#include "../harbour3d/include/harbour3d/input.hpp"
#include "../harbour3d/include/harbour3d/memory.hpp"
#include "progress.hpp"
#include <pxa/storage.hpp>
namespace tide {
using namespace pxa::input;
struct Game {
    static constexpr pxa::game::LoopOptions loop_options{16667, 20, 5};
    pxa::Context *ctx = nullptr;
    std::optional<pxa::game::Renderer> renderer;
    pxa::game::DrawBuffer<49152> buffer;
    Controller pad;
    TouchPad touch;
    pxa::ui::DisplayMetrics screen{};
    World world, suspended;
    View priorView;
    Foley sound;
    View view;
    harbour3d::PressQueue edges;
    uint64_t prev = 0;
    int count = 0;
    int skyLevel = 16;
    bool localeOverride = false;
    bool dirty = true, resized = false;
    bool failed = false;
    bool budgetReady = false;
    unsigned memoryPages = 0;
    harbour3d::MemoryBudget budget;
    void configureCaches() {
        if (budgetReady) return;
        budgetReady = true;
#ifdef __wasm__
        using Budget = harbour3d::MemoryBudget;
        budget = Budget::acquire();
        memoryPages = budget.committed / Budget::page;
        district.expand(budget.take((DistrictStream::allPages + 3u) & ~3u));
        streetTiles.expand(budget.take(StreetTiles::cacheBytes));
        unsigned projected = expandProjectionCache(budget.storage);
        budget.take(projected);
        unsigned groups = expandSceneCache(budget);
        auto &bank = sound.bank;
        bank.replay = budget.take(std::min<unsigned>(budget.storage.size(), bank.offsets[speech::count]));
        char msg[160];
        std::snprintf(msg, sizeof msg,
                      "Pier 03 heap pages=%u->%u map=%u projection=%u groups=%u voice=%u",
                      budget.initial / Budget::page, memoryPages, district.budget(), projected, groups,
                      unsigned(bank.replay.size()));
        (void)ctx->log().write(pxa::LogLevel::info, msg);
#endif
    }
    // A separate preference keeps the original checkpoint format and
    // lets the player change quality during a disposable rehearsal.
    static constexpr auto qualityKey = "tide-quality-v1";
    std::array<std::byte, 1> preference{};
    bool writingQuality = false;
    pxa::Task<void> storeQuality() {
        for (;;) {
            const auto value = preference;
            auto ok = co_await ctx->storage().set(qualityKey, value);
            if (!ok)
                (void)ctx->log().write(pxa::LogLevel::warning, "Display preference write failed");
            if (preference == value)
                break;
        }
        writingQuality = false;
        co_return pxa::Result<void>{};
    }
    void rememberGraphics() {
        preference[0] = std::byte(view.graphics.pack(view.scale));
        if (!writingQuality) {
            writingQuality = true;
            if (!ctx->tasks().start(storeQuality()))
                writingQuality = false;
        }
    }
    static constexpr auto saveKey = "tide-story-v1";
    // These keys are independent of the rolling story checkpoint. A failed
    // write never replaces the previous snapshot in memory.
    static constexpr const char *slotKeys[]={"tide-slot-1","tide-slot-2","tide-slot-3"};
    static_assert(std::size(slotKeys)==SaveMenu::count);
    Progress manual[SaveMenu::count]{};
    SaveMenu::Summary slotInfo[SaveMenu::count]{};
    static SaveMenu::Summary describe(const World &src) {
        return {src.chapter,src.ending,src.story.node};
    }
    pxa::Task<void> writeSlot(int i) {
        auto data=checkpoint(world);
        auto info=describe(world);
        if (auto ok=co_await ctx->storage().set(slotKeys[i],data);ok) {
            manual[i]=data;
            slotInfo[i]=view.saves.slots[i]=info;
            view.saves.state=SaveMenu::Written;
        } else {
            view.saves.state=SaveMenu::Failed;
            (void)ctx->log().write(pxa::LogLevel::warning,"Manual save failed");
        }
        dirty=true;
        co_return pxa::Result<void>{};
    }
    void freshView(bool preview) {
        View next{};
        next.viewport=view.viewport;
        next.scale=view.scale;
        next.graphics=view.graphics;
        next.english=view.english;
        next.touch=view.touch;
        next.lastClip=view.lastClip;
        next.preview=preview;
        view=next;
        touch.clear(view);
    }
    void manageSlot(uint32_t p) {
        auto &menu=view.saves;
        if (menu.state==SaveMenu::Writing || view.preview) return;
        int i=menu.selected;
        if (p & (controller_b|controller_start)) {
            if (menu.state==SaveMenu::Confirm) menu.state=SaveMenu::Browse;
            else menu={};
        } else if (menu.state==SaveMenu::Confirm) {
            if (!(p & controller_a)) return;
            if (menu.load) {
                if (!restoreProgress(world,manual[i])) { menu.state=SaveMenu::Failed; return; }
                freshView(false);
                writable=true;
            } else {
                menu.state=SaveMenu::Writing;
                if (!ctx->tasks().start(writeSlot(i))) menu.state=SaveMenu::Failed;
            }
        } else if (p & (controller_left|controller_right)) {
            menu.load=!menu.load;
            menu.state=SaveMenu::Browse;
        } else if (p & (controller_up|controller_down)) {
            menu.selected=(i+SaveMenu::count+(p & controller_up?-1:1))%SaveMenu::count;
            menu.state=SaveMenu::Browse;
        } else if (p & controller_a) {
            menu.state=menu.load && menu.slots[i].chapter<0 ? SaveMenu::Failed : SaveMenu::Confirm;
        }
    }
    Progress saved{}, pending{};
    bool loaded = false, writable = false, saving = false;
    pxa::Task<void> persist() {
        while (saved != pending) {
            const auto record = pending;
            if (auto result = co_await ctx->storage().set(saveKey, record); !result) {
                writable = false;
                (void)ctx->log().write(pxa::LogLevel::warning, "Tideport checkpoint write failed");
                break;
            }
            saved = record;
        }
        saving = false;
        co_return pxa::Result<void>{};
    }
    void saveChanges() {
        if (!writable || view.preview)
            return;
        pending = checkpoint(world);
        if (!saving && pending != saved) {
            saving = true;
            if (!ctx->tasks().start(persist()))
                saving = false;
        }
    }
    pxa::Result<void> on_start(pxa::Context &c, std::span<const std::byte> cfg) {
        ctx = &c;
        if (auto env = pxa::decode_start_system_environment(cfg))
            view.english = !env->is_language("zh");
        auto fs = c.window().fullscreen(pxa::WindowBarMode::hidden, pxa::WindowBarMode::hidden);
        if (!fs)
            return fs;
        if (auto display = pxa::ui::decode_start_display(cfg))
            screen = *display;
        if (screen.width < screen.height)
            (void)c.window().request_orientation(pxa::OrientationPreference::landscape);
        auto started = c.tasks().start(start());
        if (started)
            (void)c.tasks().start(sound.open(c));
        return started;
    }
    void on_window_changed(const pxa::WindowMetrics &m) {
        if (m.pixel_width && m.pixel_height &&
            (m.pixel_width != screen.width || m.pixel_height != screen.height)) {
            touch.clear(view);
            if ((screen.width < screen.height) != (m.pixel_width < m.pixel_height)) {
                std::swap(screen.safe.left, screen.safe.top);
                std::swap(screen.safe.right, screen.safe.bottom);
            }
            resized = true;
            screen.width = m.pixel_width;
            screen.height = m.pixel_height;
        }
    }
    bool readingTile = false;
    pxa::Task<void> readTile() {
        readingTile = true;
        auto job = streetTiles.request();
        if (!job.data.empty()) {
            auto part = co_await ctx->assets().read(streetTiles.path, job.offset, job.data);
            if (part || part.error() != pxa::Error::would_block) {
                if (!streetTiles.complete(job, part ? part->bytes : 0, part ? part->total_bytes : 0))
                    (void)ctx->log().write(pxa::LogLevel::warning, "Street texture read failed");
            }
            dirty = true;
        }
        readingTile = false;
        co_return pxa::Result<void>{};
    }
    bool streaming = false;
    pxa::Task<void> readDistrict(bool initial) {
        streaming = true;
        // One request in flight. At startup only prime the visible radius.
        // During play, limit I/O per frame even with a fast storage backend.
        const unsigned limit = initial ? 160 : district.urgent() ? 3 : 1;
        for (unsigned i = 0; i < limit && (initial ? district.urgent() : district.waiting()); ++i) {
            const auto job = district.request();
            if (job.data.empty())
                break;
            const unsigned revision = district.revision;
            auto part = co_await ctx->assets().read(district.path, job.offset, job.data);
            if (!part && part.error() == pxa::Error::would_block)
                break;
            if (!district.complete(part ? part->bytes : 0, part ? part->total_bytes : 0)) {
                if (district.stats.errors == 1) {
                    char msg[96];
                    std::snprintf(msg, sizeof msg, "Pier 03 district read failed at %u error=%d",
                                  job.offset, part ? 0 : int(part.error()));
                    (void)ctx->log().write(pxa::LogLevel::warning, msg);
                }
                break;
            }
            if (district.revision != revision)
                dirty = true;
            if (!initial && !ctx->foreground())
                break;
        }
        streaming = false;
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> start() {
        if (!loaded) {
            if (auto window = co_await ctx->window().snapshot(true))
                on_window_changed(*window);
            // The fast 103-pixel surface leaves only five pixels per Chinese
            // glyph on Watcher. Prefer the readable profile on round displays.
            view.scale = Viewport::preferred(screen.width, screen.height, screen.shape == 2);
            if (auto q = co_await ctx->storage().get(qualityKey, preference);
                q && *q == 1)
                view.graphics.restore(uint8_t(preference[0]), view.scale);
            Progress data{};
            auto record = co_await ctx->storage().get(saveKey, data);
            writable = record ? (*record == data.size() && restoreProgress(world, data))
                              : record.error() == pxa::Error::not_found;
            if (!writable)
                (void)ctx->log().write(pxa::LogLevel::warning, "Tideport checkpoint unavailable");
            else if (record)
                (void)ctx->log().write(pxa::LogLevel::info, "Tideport checkpoint restored");
            saved = pending = checkpoint(world);
            for (int i=0;i<SaveMenu::count;++i) {
                auto slot=co_await ctx->storage().get(slotKeys[i],manual[i]);
                if (slot && *slot==manual[i].size() && restoreProgress(suspended,manual[i]))
                    slotInfo[i]=describe(suspended);
                else if (slot || slot.error()!=pxa::Error::not_found)
                    slotInfo[i].chapter=-2;
            }
            loaded = true;
        }
        const int scale = view.scale;
        pxa::game::RenderOptions o;
        int radius = int(*std::max_element(screen.corners.begin(), screen.corners.end()));
        auto s = screen.safe;
        view.viewport = Viewport::fit(screen.width, screen.height, view.graphics.resolution(scale),
                                      screen.shape == 2, s.left, s.top, s.right, s.bottom, radius);
        if (!view.viewport.nativeChoice) view.graphics.native = false;
        resized = false;
        o.width = view.width();
        o.height = view.height();
        o.buffers = 2;
        o.direct_scanout = true;
        o.max_draw_bytes = 49152;
        o.scratch = pxa::game::Scratch::depth16;
        auto t = co_await ctx->game().create(o);
        if (!t) {
            if (view.graphics.lowerResolution(view.scale)) {
                (void)ctx->log().write(pxa::LogLevel::warning, "Render target unavailable, reducing resolution");
                rememberGraphics();
                co_return co_await start();
            }
            char error[96];
            std::snprintf(error, sizeof error, "Pier 03 render target %dx%d failed (%d)", view.width(),
                          view.height(), int(t.error()));
            (void)ctx->log().write(pxa::LogLevel::error, error);
            co_return std::unexpected(t.error());
        }
        auto ok = upload(*t, buffer.bytes(), scale, view.viewport.hud.unit);
        if (!ok) {
            if (view.graphics.lowerResolution(view.scale)) {
                // Release both frame buffers and depth before trying a smaller surface.
                t = std::unexpected(ok.error());
                rememberGraphics();
                co_return co_await start();
            }
            (void)ctx->log().write(pxa::LogLevel::error, "Tideport texture upload failed");
            co_return std::unexpected(ok.error());
        }
        configureCaches();
        if (!streaming && !district.stats.loads) {
            prepareDistrict(world, view);
            (void)co_await readDistrict(true);
        }
        renderer.emplace(std::move(*t));
        char dimensions[112];
        std::snprintf(dimensions, sizeof dimensions,
                      "Pier 03 display=%ux%u render=%dx%d shape=%u quality=%d", screen.width,
                      screen.height, view.width(), view.height(), screen.shape, view.graphics.resolution(scale));
        (void)ctx->log().write(pxa::LogLevel::info, dimensions);
        skyLevel = 16;
        prev = 0;
        dirty = true;
        draw();
        co_return pxa::Result<void>{};
    }
    void draw() {
        if (!renderer || !ctx->foreground())
            return;
        world.story.voiced = world.mandarin;
        if (view.paused)
            rewindDialogue();
        saveChanges();
        sound.stream(world, view.film.take(), view.paused || view.largeMap);
        sound.tick(world, view.paused || view.largeMap,
                   pad.down(controller_b) || (view.touchHeld & controller_b));
        if (!readingTile && !streetTiles.flush(*renderer, buffer.bytes()))
            (void)ctx->log().write(pxa::LogLevel::warning, "Street texture upload failed");
        syncSky(*renderer, buffer.bytes(), world.daylight(), skyLevel, world.story.weather());
        for (int pass = 0; pass < 2; pass++) {
            auto f = renderer->frame(buffer);
            scene(f, world, view, &*renderer);
            hud(f, world, view, &*renderer);
            if (fontChanged()) {
                if (!flushFont(*renderer, buffer.bytes(), view.scale)) {
                    dirty = true;
                    return;
                }
                continue;
            }
            // On a cold cut keep the last complete scene on screen until
            // the deck or room enclosing the new camera has arrived.
            if (!view.largeMap && !view.paused && district.awaitingSupport()) {
                if (!streaming)
                    (void)ctx->tasks().start(readDistrict(false));
                dirty = true;
                return;
            }
            auto ok = f.submit();
            dirty = !ok;
            if (!ok && ok.error() != pxa::Error::would_block && !failed) {
                failed = true;
                char s[96];
                snprintf(s, sizeof(s), "Tideport submit error=%d bytes=%u", int(ok.error()),
                         unsigned(f.bytes_used()));
                (void)ctx->log().write(pxa::LogLevel::error, s);
            }
            if (!streaming && district.waiting() && !view.largeMap)
                (void)ctx->tasks().start(readDistrict(false));
            if (!readingTile && !view.largeMap && !district.urgent() && streetTiles.waiting())
                (void)ctx->tasks().start(readTile());
            if (++count % 150 == 1) {
                if (auto t = renderer->telemetry()) {
                    char msg[288];
                    snprintf(
                        msg, sizeof(msg),
                        "Tideport mem64k=%u reuse=%u car=%d night=%d stage=%d scale=%d bytes=%u visible=%llu dropped=%llu "
                        "rejected=%u raster_us=%u pages=%u evict=%u peak=%u read=%u errors=%u tiles=%u swaps=%u tileErr=%u",
                        memoryPages, replayedGroups(), world.driving, world.isNight(), world.stage, view.scale,
                        unsigned(f.bytes_used()), (unsigned long long)t->visible_frames,
                        (unsigned long long)t->dropped_frames, t->rejected_lists,
                        t->last_host_raster_us, district.stats.loads, district.stats.evictions,
                        district.stats.highWater, district.stats.bytes, district.stats.errors,
                        streetTiles.stats.uploads, streetTiles.stats.evictions, streetTiles.stats.errors);
                    (void)ctx->log().write(pxa::LogLevel::info, msg);
                }
            }
            return;
        }
    }
    pxa::Result<bool> on_event(pxa::Context &, const pxa::Event &event) {
        auto env = pxa::decode_system_environment(event);
        if (!env)
            return false;
        if (!localeOverride) {
            view.english = !env->is_language("zh");
            dirty = true;
            draw();
        }
        return true;
    }
    void on_pointer(pxa::Context &, const Pointer &e) {
        auto px = pxa::ui::canvas_to_surface_coordinate(e.x, screen);
        auto py = pxa::ui::canvas_to_surface_coordinate(e.y, screen);
        if (!renderer)
            return;
        edges.push(touch.surfacePointer(e, px, py, screen.width, screen.height, renderer->info(), world, view));
        dirty = true;
    }
    void on_controller(pxa::Context &, const ControllerState &e) {
        auto old = pad.buttons();
        if (!pad.update(e))
            return;
        if (pad.buttons() && view.touch) {
            touch.clear(view);
            view.touch = false;
            view.tilt = 0;
        }
        if (!e.connected) {
            if (view.touch)
                return;
            view.paused = true;
            view.largeMap = false;
            view.entry = -1;
            view.confirmReset = false;
            edges.clear();
            dirty = true;
            return;
        }
        edges.push(pad.buttons() & ~old);
    }
    void on_frame(pxa::Context &, const pxa::game::FrameTick &tick) {
        if (!renderer)
            return;
        if (resized) {
            renderer.reset();
            if (!ctx->tasks().start(start()))
                (void)ctx->log().write(pxa::LogLevel::error, "Tideport resize failed");
            return;
        }
        const float dt = prev && prev < tick.timestamp_us
                             ? std::min(.10f, float(tick.timestamp_us - prev) * 1e-6f)
                             : 1 / 30.f;
        prev = tick.timestamp_us;
        const bool playing = !view.paused && !view.largeMap && !world.story.showing &&
                             world.talk == Conversation::None;
        auto p = playing ? edges.take(controller_up|controller_down|controller_left|controller_right)
                         : edges.pop();
        if (world.story.showing && !view.paused && !(p & controller_start)) {
            touch.clear(view);
            view.elapsed += dt;
            world.nightTick(sound.awaitingVoice() ? 0.f : dt, p & controller_a, p & controller_b,
                            int(bool(p & (controller_down | controller_right))) -
                                int(bool(p & (controller_up | controller_left))));
            draw();
            return;
        }
        if (world.talk != Conversation::None && !view.paused && !(p & controller_start)) {
            touch.clear(view);
            if (view.film.playing()) {
                view.elapsed += dt;
                if (!(p & (controller_a | controller_b | controller_start)))
                    sound.syncShot(view.film, dt);
                bool hold = sound.awaitingVoice() || (view.film.prologue() && district.awaitingSupport());
                view.film.tick(hold ? 0.f : dt, p & controller_a, p & (controller_b | controller_start));
                draw();
                return;
            }
            if (p || dirty) {
                auto old = world.talk;
                world.step({.up = bool(p & controller_up),
                            .down = bool(p & controller_down),
                            .action = bool(p & controller_a),
                            .cancel = bool(p & (controller_b | controller_start))},
                           0);
                if (world.talk != old && old == Conversation::Cafe && view.film.end == sceneId::CafeCount) {
                    view.cafeReturn = .92f;
                }
                if (world.talk != old)
                    view.film.start(world);
                draw();
            }
            return;
        }
        if (view.paused && view.graphicsMenu.open()) {
            if (p) {
                const int oldScale = view.scale;
                const auto old = view.graphics;
                graphicsInput(view, p, Viewport::preferred(screen.width, screen.height, screen.shape == 2));
                const bool resize = old.resolution(oldScale) != view.graphics.resolution(view.scale);
                if (old != view.graphics || resize)
                    rememberGraphics();
                if (!view.graphicsMenu.open() || resize) {
                    edges.clear();
                    touch.clear(view);
                }
                if (resize) {
                    renderer.reset();
                    if (!ctx->tasks().start(start()))
                        (void)ctx->log().write(pxa::LogLevel::error, "Tideport renderer restart failed");
                    return;
                }
                dirty = true;
            }
            if (dirty) draw();
            return;
        }
        if (view.paused && view.saves.open()) {
            if (p) {
                manageSlot(p);
                if (view.saves.state==SaveMenu::Confirm) edges.clear();
                dirty=true;
            }
            if (dirty) draw();
            return;
        }
        if (view.paused && view.clip>=0) {
            int &i=view.clip;
            if (p & (controller_start|controller_b|controller_select)) i=-1;
            else if (p & (controller_up|controller_down))
                i=(i+clipCount+(p & controller_up?-1:1))%clipCount;
            else if (p & (controller_left|controller_right|controller_l|controller_r))
                i=rehearsal::pageStep(i,p & (controller_left|controller_l)?-1:1);
            else if (p & controller_a) {
                if (!view.preview) {
                    suspended=world;
                    priorView=view;
                    priorView.clip=-1;
                }
                view.lastClip=i;
                freshView(true);
                rehearsal::begin(world,view.film,rehearsal::entry(view.lastClip));
            }
            if (dirty || p) draw();
            return;
        }
        if (view.paused && view.confirmReset) {
            if (p & controller_a) {
                const bool mandarin = world.mandarin;
                world = World{};
                world.mandarin = mandarin;
                writable = true;
                if (!saving)
                    saved = {};
                freshView(false);
                view.lastClip = 0;
                dirty = true;
            } else if (p & (controller_b | controller_start | controller_y)) {
                view.confirmReset = false;
                dirty = true;
            }
            if (dirty)
                draw();
            return;
        }
        if (p & controller_start) {
            edges.clear();
            view.shoulderDir = 0;
            touch.clear(view);
            view.paused = !view.paused;
            view.clip = -1;
            view.largeMap = false;
            view.entry = -1;
            view.confirmReset = false;
            dirty = true;
            p = 0;
        }
        if (view.paused) {
            if (p & controller_select) {
                view.clip=view.lastClip;
                draw();
                return;
            }
            if (p & controller_b) {
                if (view.preview) {
                    const auto current=view;
                    world=suspended;
                    view=priorView;
                    view.viewport=current.viewport;
                    view.scale=current.scale;
                    view.graphics=current.graphics;
                    view.touch=current.touch;
                    view.english=current.english;
                    view.lastClip=current.lastClip;
                    view.paused=false;
                    touch.clear(view);
                } else {
                    view.saves={};
                    view.saves.selected=0;
                    std::copy_n(slotInfo,SaveMenu::count,view.saves.slots);
                }
                draw();
                return;
            }
            if (view.preview && (p & controller_y)) {
                freshView(true);
                rehearsal::begin(world,view.film,shift::Upper);
                draw();
                return;
            }
            if (p & (controller_left | controller_right)) {
                world.mandarin = !world.mandarin;
                if (world.story.showing && !world.story.picking && world.story.line)
                    world.story.time = 0;
                view.film.mandarin = world.mandarin;
                dirty = true;
            }
            if (p & (controller_l | controller_r)) {
                localeOverride = true;
                view.english = !view.english;
                dirty = true;
            }
            if (p & (controller_up | controller_down)) {
                world.setTime(world.minutes + ((p & controller_up) ? 60.f : -60.f));
                dirty = true;
            }
            if (p & controller_x) {
                edges.clear();
                touch.clear(view);
                view.graphicsMenu.row = GraphicsMenu::Resolution;
                draw();
                return;
            }
            if (p & controller_a) {
                view.paused = false;
                dirty = true;
            }
            if ((p & controller_y) && !view.preview) {
                view.confirmReset = true;
                dirty = true;
            }
            if (dirty)
                draw();
            return;
        }
        if (p & controller_select) {
            view.shoulderDir = 0;
            touch.clear(view);
            view.largeMap = !view.largeMap;
            view.entry = -1;
            dirty = true;
        }
        if (view.largeMap) {
            bool story = chart::paging(world);
            if (p & controller_x) {
                view.entry = view.entry < 0 ? world.chapter : -1;
                dirty = true;
            } else if (p & (controller_left | controller_right | controller_l | controller_r)) {
                const int dir = p & (controller_right | controller_r) ? 1 : -1;
                if (view.entry >= 0) {
                    int n = world.chapter + 1;
                    if (story)
                        view.entry = (view.entry + n + dir) % n;
                } else if (!chart::locked(world)) {
                    int route = world.navigation;
                    do {
                        route = (route + navCount + dir) % navCount;
                    } while (!world.canNavigate(route));
                    chart::select(world, route);
                }
                dirty = true;
            } else if (p & (controller_a | controller_b)) {
                if (view.entry >= 0)
                    view.entry = -1;
                else
                    view.largeMap = false;
                dirty = true;
            }
            if (dirty)
                draw();
            return;
        }

        // A quick shoulder tap tunes a station. Holding the same key still
        // looks around without switching stations on release.
        int look = pad.down(controller_r) - pad.down(controller_l);
        if (world.driving && pad.down(controller_l) && pad.down(controller_r)) {
            if (p & (controller_l | controller_r))
                view.changeCamera();
            p &= ~(controller_l | controller_r);
            look = 0;
        } else if (world.driving && !view.touch) {
            if (p & (controller_l | controller_r)) {
                view.shoulderDir = (p & controller_r) ? 1 : -1;
                view.shoulderTime = 0;
            }
            if (!look && view.shoulderDir) {
                if (view.shoulderTime < .24f)
                    world.tune(view.shoulderDir);
                view.shoulderDir = 0;
            }
            if (look && (!view.shoulderDir || (view.shoulderTime += dt) < .24f))
                look = 0;
        } else
            view.shoulderDir = 0;
        if (!view.touch)
            view.orbit +=
                ((look ? look * (detail::pi * .5f) : 0.f) - view.orbit) * std::min(1.f, dt * 9);
        if (world.driving && !view.touch && pad.down(controller_y))
            view.orbit = detail::pi;
        const auto held = pad.buttons() | p | view.touchHeld;
        Input in{bool(held & controller_up),   bool(held & controller_down),
                 bool(held & controller_left), bool(held & controller_right),
                 bool(p & controller_a),       bool(held & controller_b),
                 bool(held & controller_b)};
        in.light = world.driving && (p & controller_x);
        in.cancel = world.sailing && (p & controller_b);
        in.jump = !world.driving && (p & controller_x);
        in.attack = bool(p & controller_y);
        TouchPad::move(view, world, in);
        if (world.driving && view.touch && (p & (controller_l | controller_r)))
            world.tune((p & controller_r) ? 1 : -1);
        const bool onBike=world.bike.riding, inCar=world.driving;
        view.advance(world, in, dt);
        if (onBike!=world.bike.riding || inCar!=world.driving ||
            world.story.showing || world.talk!=Conversation::None)
            edges.clear();
        if (world.talk != Conversation::None) {
            touch.clear(view);
            view.film.start(world);
        }
        draw();
    }
    // A stopped stream resumes from its beginning, so keep the animation
    // with it. Never reset a decision, an establishing shot, or a title card.
    void rewindDialogue() {
        if (world.mandarin && world.story.showing && !world.story.picking && world.story.line)
            world.story.time = 0;
        if (view.film.playing() && view.film.time >= 0)
            view.film.time = 0;
    }
    void on_background(pxa::Context &) {
        rewindDialogue();
        sound.pause();
        view.shoulderDir = 0;
        edges.clear();
        touch.clear(view);
        pad.reset();
        view.paused = true;
        view.largeMap = false;
        view.entry = -1;
        view.confirmReset = false;
        dirty = true;
        prev = 0;
    }
    void on_foreground(pxa::Context &c) {
        prev = 0;
        dirty = true;
        (void)c.window().fullscreen(pxa::WindowBarMode::hidden, pxa::WindowBarMode::hidden);
        draw();
    }
};
} // namespace tide
PXA_APPLICATION(tide::Game)
