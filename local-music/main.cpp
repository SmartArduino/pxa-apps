// SPDX-License-Identifier: MIT
#include "../common/media/chrome.hpp"
#include "music_file.hpp"
#include "../common/transfer/transfer.hpp"
#include <memory>
#include "../common/media/decoder.hpp"
#include "../common/media/repeat.hpp"
#include <pxa/app.hpp>
#include <pxa_audio.h>
#include <pxa_clock.h>
#include <pxa/ui_environment.hpp>
#include <pxa/ui_layout.hpp>
#include <pxa/ui_refresh.hpp>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <utility>

using namespace pxa::ui;
using namespace pxa::ui::literals;
using Clock = std::chrono::steady_clock;

namespace local_music {
constexpr auto directory_mode = pxa::OpenMode::read | pxa::OpenMode::directory;
constexpr char grant_key[] = "music.directory";
constexpr uint32_t background = 0x111523ff, panel = 0x20273aff;
constexpr uint32_t ink = 0xf4f4ffff, muted = 0xb5bfdaff, accent = 0xb7a4ffff;

// Glyphs from PXA's bundled icon font (Font::icon).
namespace glyph {
constexpr char play[] = "\uf04b", pause[] = "\uf04c", back[] = "\uf053", next[] = "\uf054";
constexpr char up[] = "\uf077", folder[] = "\uf07b", upload[] = "\uf093", done[] = "\uf00c";
}
// Buttons lay out their label as a child in a horizontal row.
auto action_button(auto&& label, auto click) {
    return Button(std::forward<decltype(label)>(label)).on_click(std::move(click))
        .justify(Justify::center).padding(4_dp).height(44_dp);
}

auto toolbar_button(const char* icon, auto click) {
    return action_button(icon, std::move(click)).font(Font::icon).width(44_dp);
}

// The inner row clips a single natural-width filename at the button's padding.
template<class Click>
struct FileButton : ViewModifiers {
    static constexpr Capacity capacity{3, 0, 1};
    std::string label;
    Click open;

    FileButton(std::string text, Click click) : label(std::move(text)), open(std::move(click)) {}

    template<class Page> bool render(Page& page, uint32_t parent) {
        const auto node = page.create(parent, protocol::control, protocol::button);
        auto& tx = page.transaction();
        auto content = Row(Text(std::string_view(label)).font(Font::body).rgba(ink)).fill();
        return node && tx.u8(node, protocol::layout, protocol::row) &&
            tx.u8(node, protocol::align, uint8_t(Align::center)) &&
            tx.u64(node, protocol::event_mask, 1) && page.on_click(node, open) &&
            content.render(page, node);
    }
};

std::string time_text(uint64_t ms) {
    char value[24];
    const auto seconds = static_cast<unsigned long long>(ms / 1000);
    std::snprintf(value, sizeof(value), "%llu:%02llu", seconds / 60, seconds % 60);
    return value;
}

struct MusicApp {
    using Entry = pxa::DirectoryEntry;
    struct Track {
        std::string name, path;
        uint64_t size = 0;
    };
    pxa::Context* context = nullptr;
    Environment<> environment;
    State<uint32_t> revision{0};
    State<std::string> status{"选择 SD 卡上的音乐目录"};
    State<std::string> elapsed{"0:00 / 0:00"}, transport_label{glyph::play};
    State<std::string> repeat_label{"播完停止"};
    State<int> progress{0};
    pxa::Permission directory_permission, audio_permission;
    pxa::Directory root, root_reader;
    std::unique_ptr<media::Transfer> transfer;
    static constexpr int qr_side = 148;
    CanvasRef qr_canvas;
    bool qr_drawn=false;
    State<bool> sharing{false}, qr_visible{false};
    State<std::string> share_address{""}, share_status{""};
    unsigned transfer_revision=0;
    pxa::File folder;
    std::array<std::byte, 16> grant{};
    static constexpr unsigned page_size = 6;
    std::array<Entry, page_size + 1> entries{};
    unsigned count = 0, page = 0, next_page = 0;
    bool shelf_busy = false, player_open = false, foreground = false;
    std::string path;
    Track track;
    bool pump_active = false, want_play = false;
    media::RepeatMode repeat_mode = media::RepeatMode::off;
    uint64_t cursor_ms = 0, total_ms = 0;
    unsigned playback_epoch = 0;
    media::Decoder decoder;
    std::array<uint8_t, 16384> input{};
    std::array<uint8_t, 14 + PXA_AUDIO_ENCODED_PACKET_BYTES> encoded{};
    std::coroutine_handle<> tick_waiter;
    size_t input_first = 0, input_end = 0;
    uint64_t remaining = 0;

    struct NextTick {
        MusicApp& app;
        bool await_ready() const noexcept { return false; }
        void await_suspend(std::coroutine_handle<> waiter) const noexcept { app.tick_waiter=waiter; }
        void await_resume() const noexcept {}
        ~NextTick() { app.tick_waiter={}; }
    };
    void wake_player() {
        if (auto waiter = std::exchange(tick_waiter, {})) waiter.resume();
    }
    void redraw() { revision.set(revision.get() + 1); }
    void report(std::string_view prefix, pxa::Error error) {
        const auto line = std::string(prefix) + "（" + std::to_string(int(error)) + "）";
        status.set(line);
        (void)context->log().write(pxa::LogLevel::warning, line);
    }
    void display_progress() {
        const auto value = time_text(cursor_ms) + " / " + time_text(total_ms);
        if (elapsed.get() != value) elapsed.set(value);
        const int ratio = total_ms ? int(std::min<uint64_t>(1000, cursor_ms * 1000 / total_ms)) : 0;
        if (progress.get() != ratio) progress.set(ratio);
    }
    void start_work(pxa::Task<void> task) {
        if (auto started = context->tasks().start(std::move(task)); !started) {
            shelf_busy = pump_active = want_play = false;
            report("后台任务启动失败", started.error());
        }
    }
    pxa::Task<void> choose(bool restore) {
        auto result = co_await open_directory(restore);
        shelf_busy = false;
        if (!result && !restore) report("无法打开音乐目录", result.error());
        redraw();
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> open_directory(bool restore,bool supplied=false) {
        if (restore && !supplied) {
            auto loaded = co_await context->storage().get(grant_key, grant);
            if (!loaded || *loaded != grant.size()) co_return pxa::Result<void>{};
        }
        if (!directory_permission) {
            auto acquired = co_await context->permissions().acquire("fs.user-directory", "read");
            if (!acquired) co_return std::unexpected(acquired.error());
            directory_permission = std::move(*acquired);
        }
        if (restore) {
            auto opened = co_await context->fs().open_grant(directory_permission, grant);
            if (!opened) co_return std::unexpected(opened.error());
            root = std::move(*opened);
        } else {
            auto selected = co_await context->fs().request_directory(directory_permission, "选择 SD 卡根目录或音乐文件夹");
            if (!selected) co_return std::unexpected(selected.error());
            root = std::move(selected->root);
            grant = selected->id;
            (void)co_await context->storage().set(grant_key, grant);
        }
        path.clear();
        co_return co_await scan(0, true);
    }
    pxa::Task<void> scan(unsigned target, bool reset) {
        if (reset) {
            (void)folder.close();
            (void)root_reader.close();
            next_page = 0;
            count = 0;
            if (path.empty()) {
                auto opened = co_await context->fs().open_grant(directory_permission, grant);
                if (!opened) co_return std::unexpected(opened.error());
                root_reader = std::move(*opened);
            } else {
                auto opened = co_await root.open(path, directory_mode);
                if (!opened) co_return std::unexpected(opened.error());
                folder = std::move(*opened);
            }
        }
        unsigned examined = 0;
        while (next_page <= target) {
            if (count > page_size) {
                entries[0] = std::move(entries[page_size]);
                count = 1;
            } else count = 0;
            while (count < entries.size()) {
                auto item = path.empty() ? co_await root_reader.next() : co_await folder.next();
                if (!item) co_return std::unexpected(item.error());
                if (!*item) break;
                if ((**item).info.kind == pxa::FileKind::directory || codec((**item).name()) != Codec::none)
                    entries[count++] = std::move(**item);
                if (++examined % 32 == 0) {
                    if (auto tick = co_await context->clock().yield(); !tick) co_return tick;
                }
            }
            ++next_page;
            if (count <= page_size) break;
        }
        page = next_page - 1;
        status.set(count ? "" : "目录中没有可播放的音乐");
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> load_page(unsigned target, bool reset) {
        auto loaded = co_await scan(target, reset);
        shelf_busy = false;
        if (!loaded) report("目录读取失败", loaded.error());
        redraw();
        co_return pxa::Result<void>{};
    }
    void browse(unsigned target, bool reset) {
        if (shelf_busy || !root) return;
        shelf_busy = true;
        start_work(load_page(target, reset));
    }
    void go_up() {
        if (shelf_busy || path.empty()) return;
        const auto slash = path.rfind('/');
        if (slash == path.npos) path.clear(); else path.resize(slash);
        browse(0, true);
    }
    void open_entry(unsigned index) {
        if (shelf_busy || index >= std::min(page_size, count)) return;
        const auto& entry = entries[index];
        auto full_path = path.empty() ? entry.bytes : path + "/" + entry.bytes;
        if (entry.info.kind == pxa::FileKind::directory) {
            path = std::move(full_path);
            browse(0, true);
            return;
        }
        track = {entry.bytes, std::move(full_path), entry.info.size};
        player_open = want_play = true;
        cursor_ms = total_ms = 0;
        ++playback_epoch;
        display_progress();
        redraw();
        kick();
    }

    void change_repeat_mode() {
        repeat_mode = media::next_repeat_mode(repeat_mode, true);
        switch (repeat_mode) {
        case media::RepeatMode::off: repeat_label.set("播完停止"); break;
        case media::RepeatMode::one: repeat_label.set("单曲循环"); break;
        case media::RepeatMode::folder: repeat_label.set("目录循环"); break;
        }
    }

    pxa::Task<std::optional<Track>> next_track(pxa::Directory& repeat_root, pxa::File& repeat_folder,
                                               media::RepeatDirectory& order, unsigned epoch) {
        if (!repeat_root && !repeat_folder) {
            if (path.empty()) {
                auto opened = co_await context->fs().open_grant(directory_permission, grant);
                if (!opened) co_return std::unexpected(opened.error());
                repeat_root = std::move(*opened);
            } else {
                auto opened = co_await root.open(path, directory_mode);
                if (!opened) co_return std::unexpected(opened.error());
                repeat_folder = std::move(*opened);
            }
        }
        unsigned examined = 0;
        std::string name;
        uint64_t size = 0;
        while (current(epoch) && repeat_mode == media::RepeatMode::folder) {
            auto item = repeat_root ? co_await repeat_root.next() : co_await repeat_folder.next();
            if (!item) co_return std::unexpected(item.error());
            if (!current(epoch) || repeat_mode != media::RepeatMode::folder) break;
            if (!*item) {
                (void)repeat_root.close();
                (void)repeat_folder.close();
                name = std::move(order.first_name);
                size = order.first_size;
                order = {};
                break;
            }
            auto& file = **item;
            if (file.info.kind == pxa::FileKind::regular && codec(file.name()) != Codec::none &&
                order.consider(file.name(), file.info.size, track.name)) {
                name = std::move(file.bytes);
                size = file.info.size;
                break;
            }
            if (++examined % 32 == 0) {
                if (auto tick = co_await context->clock().yield(); !tick)
                    co_return std::unexpected(tick.error());
            }
        }
        if (name.empty()) co_return std::optional<Track>{};
        auto full_path = path.empty() ? name : path + "/" + name;
        co_return std::optional{Track{std::move(name), std::move(full_path), size}};
    }

    pxa::Task<void> read_exact(pxa::File& file, uint64_t offset, std::span<uint8_t> data) {
        auto at = co_await file.seek(int64_t(offset));
        if (!at) co_return std::unexpected(at.error());
        while (!data.empty()) {
            auto read = file.read(std::as_writable_bytes(data));
            if (read && *read) data = data.subspan(*read);
            else if (!read && read.error() == pxa::Error::would_block) {
                if (auto tick = co_await context->clock().yield(); !tick) co_return tick;
            } else co_return std::unexpected(read ? pxa::Error::protocol_error : read.error());
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<Format> inspect_wave(pxa::File& file, uint64_t size) {
        if (size < 12) co_return std::unexpected(pxa::Error::protocol_error);
        if (auto read = co_await read_exact(file, 0, std::span(input).first(12)); !read)
            co_return std::unexpected(read.error());
        if (std::memcmp(input.data(), "RIFF", 4) || std::memcmp(input.data() + 8, "WAVE", 4))
            co_return std::unexpected(pxa::Error::unsupported);
        const auto end = std::min(size, uint64_t(le(input.data() + 4, 4)) + 8);
        Format format{Codec::wav};
        for (uint64_t at = 12; at + 8 <= end;) {
            if (auto read = co_await read_exact(file, at, std::span(input).first(8)); !read)
                co_return std::unexpected(read.error());
            const auto length = le(input.data() + 4, 4);
            at += 8;
            if (length > end - at) break;
            if (!std::memcmp(input.data(), "fmt ", 4)) {
                if (length < 16) break;
                if (auto read = co_await read_exact(file, at, std::span(input).first(16)); !read)
                    co_return std::unexpected(read.error());
                if (!wave_format(input.data(), format)) co_return std::unexpected(pxa::Error::unsupported);
            } else if (!std::memcmp(input.data(), "data", 4)) {
                format.first = at;
                format.end = at + length;
            }
            if (format.first && format.rate) {
                format.frames = (format.end - format.first) / (format.channels * 2);
                if (!format.frames) break;
                format.end = format.first + format.frames * format.channels * 2;
                co_return format;
            }
            at += uint64_t(length) + (length & 1u);
        }
        co_return std::unexpected(pxa::Error::protocol_error);
    }
    pxa::Task<Format> inspect_compressed(pxa::File& file, uint64_t size, Codec encoding) {
        if (size < 10) co_return std::unexpected(pxa::Error::protocol_error);
        if (auto read = co_await read_exact(file, 0, std::span(input).first(10)); !read)
            co_return std::unexpected(read.error());
        const auto start = id3_bytes(input.data());
        if (start >= size) co_return std::unexpected(pxa::Error::protocol_error);
        const auto count = size_t(std::min<uint64_t>(input.size(), size - start));
        if (auto read = co_await read_exact(file, start, std::span(input).first(count)); !read)
            co_return std::unexpected(read.error());
        if (encoding == Codec::aac) {
            const auto first=adts_header(input.data(),count);
            if (!first.bytes || first.bytes > size-start) co_return std::unexpected(pxa::Error::unsupported);
            unsigned samples=0, bytes=0;
            for (size_t at=0; at<count;) {
                const auto frame=adts_header(input.data()+at,count-at);
                if (!frame.bytes || frame.rate!=first.rate || frame.channels!=first.channels || frame.bytes>count-at)
                    break;
                at+=frame.bytes; bytes+=frame.bytes; samples+=1024;
            }
            if (!bytes) co_return std::unexpected(pxa::Error::protocol_error);
            co_return Format{encoding,first.channels,first.rate,start,size,
                uint64_t(double(size-start)*samples/bytes)};
        }
        mp3dec_frame_info_t info{};
        decoder.reset();
        const int samples = decoder.decode(input.data(), int(count), info);
        if (!samples || info.layer != 3 || info.hz < 8000 || info.hz > 48000 ||
            info.channels < 1 || info.channels > 2 || info.bitrate_kbps <= 0 ||
            info.frame_offset < 0 || info.frame_offset >= info.frame_bytes)
            co_return std::unexpected(pxa::Error::unsupported);
        Format format{Codec::mp3, uint8_t(info.channels), uint32_t(info.hz), start + uint64_t(info.frame_offset), size};
        format.frames = mp3_xing_frames(input.data() + info.frame_offset, info.frame_bytes - info.frame_offset, samples);
        if (!format.frames) format.frames = uint64_t(double(size - format.first) * 8 * info.hz / (info.bitrate_kbps * 1000));
        co_return format;
    }
    pxa::Task<void> setup(pxa::File& file, uint64_t at, uint64_t end) {
        auto position = co_await file.seek(int64_t(at));
        if (!position || *position != at) co_return std::unexpected(position ? pxa::Error::io_error : position.error());
        input_first = input_end = 0;
        remaining = end - at;
        decoder.reset();
        co_return pxa::Result<void>{};
    }
    pxa::Result<size_t> fill(pxa::File& file) {
        if (!remaining) return size_t{0};
        if (input_first && input_end - input_first < 8192) {
            std::memmove(input.data(), input.data() + input_first, input_end - input_first);
            input_end -= input_first;
            input_first = 0;
        }
        const auto count = size_t(std::min<uint64_t>({4096, input.size() - input_end, remaining}));
        if (!count) return size_t{0};
        auto received = file.read(std::as_writable_bytes(std::span(input).subspan(input_end, count)));
        if (!received) return std::unexpected(received.error());
        if (!*received) return std::unexpected(pxa::Error::io_error);
        input_end += *received;
        remaining -= *received;
        return *received;
    }

    bool current(unsigned epoch) const { return foreground && want_play && playback_epoch == epoch; }
    pxa::Task<bool> stream(Track playing, unsigned epoch, uint64_t start_ms) {
        if (!audio_permission) {
            auto acquired = co_await context->permissions().acquire("audio.playback", "media");
            if (!acquired) co_return std::unexpected(acquired.error());
            audio_permission = std::move(*acquired);
        }
        auto file = co_await root.open(playing.path);
        if (!file) co_return std::unexpected(file.error());
        const auto encoding=codec(playing.name);
        auto decoded = encoding == Codec::wav ? co_await inspect_wave(*file, playing.size)
            : co_await inspect_compressed(*file, playing.size, encoding);
        if (!decoded) co_return std::unexpected(decoded.error());
        if (!current(epoch)) co_return false;
        const Format format = *decoded;
        total_ms = format.duration_ms();
        start_ms = std::min(start_ms, total_ms);
        cursor_ms = start_ms;
        display_progress();
        auto opened = co_await context->audio().open_pcm(audio_permission, format.rate, format.channels, true);
        if (!opened) co_return std::unexpected(opened.error());
        if (!current(epoch)) co_return false;
        auto& speaker = *opened;
        if (auto graph=co_await speaker.graph(0); !graph) co_return std::unexpected(graph.error());
        const bool aac = encoding == Codec::aac;
        if (aac) {
            const auto configured=pxa_audio_configure_encoded(speaker.handle(),PXA_AUDIO_ENCODED_AAC_ADTS);
            if (configured) co_return std::unexpected(pxa::Error(configured));
            pxa_store_u16(encoded.data(),1); pxa_store_u16(encoded.data()+2,0);
        }
        if (auto set = co_await setup(*file, format.seek_offset(start_ms), format.end); !set)
            co_return std::unexpected(set.error());
        if (!current(epoch)) co_return false;
        (void)context->log().write(pxa::LogLevel::info, "LOCAL_MUSIC rate=" + std::to_string(format.rate) +
            " channels=" + std::to_string(format.channels) + " duration_ms=" + std::to_string(total_ms));
        status.set(aac ? "AAC-LC · ADTS" : format.codec == Codec::mp3 ? "MP3" : "WAV · PCM 16 位");
        transport_label.set(glyph::pause);
        const unsigned stride = format.channels * 2;
        const unsigned quantum = (format.rate / 50) * stride;
        std::span<const std::byte> pending;
        auto query_at = Clock::now();
        bool ended = false, aligned = !start_ms, finish_sent = false;
        uint64_t submitted = 0;
        const auto pcm_frames = start_ms ? std::min<uint64_t>(format.frames, start_ms * format.rate / 1000) : 0;
        while (current(epoch)) {
            for (unsigned work = 0; work < 12 && !ended; ++work) {
                if (pending.empty()) {
                    const size_t buffered = input_end - input_first;
                    const unsigned refill = aac ? 8192 : format.codec == Codec::mp3 ? 4096u : quantum;
                    if (buffered < refill && remaining) {
                        auto filled = fill(*file);
                        if (!filled && filled.error() != pxa::Error::would_block) co_return std::unexpected(filled.error());
                        if (!filled) { break; }
                    }
                    const size_t available = input_end - input_first;
                    if (!available || (format.codec == Codec::wav && available < stride && !remaining)) {
                        ended = true;
                        break;
                    }
                    if (aac) {
                        auto frame=adts_header(input.data()+input_first,available);
                        if (!aligned) {
                            while ((!frame.bytes || frame.rate!=format.rate || frame.channels!=format.channels) &&
                                   input_end-input_first>=7) {
                                ++input_first;
                                frame=adts_header(input.data()+input_first,input_end-input_first);
                            }
                            if (!frame.bytes) {
                                if (!remaining) ended=true;
                                continue;
                            }
                            aligned=true;
                        }
                        if (!frame.bytes || frame.rate!=format.rate || frame.channels!=format.channels)
                            co_return std::unexpected(pxa::Error::protocol_error);
                        if (frame.bytes > input_end-input_first) {
                            if (!remaining) co_return std::unexpected(pxa::Error::protocol_error);
                            continue;
                        }
                        pxa_store_u64(encoded.data()+4,(pcm_frames+submitted)*1000000/format.rate);
                        pxa_store_u16(encoded.data()+12,frame.bytes);
                        std::memcpy(encoded.data()+14,input.data()+input_first,frame.bytes);
                        const auto wrote=pxa_audio_write_encoded(speaker.handle(),encoded.data(),14+frame.bytes);
                        if (wrote==PXA_STATUS_WOULD_BLOCK) break;
                        if (wrote!=14+frame.bytes)
                            co_return std::unexpected(wrote<0 ? pxa::Error(wrote) : pxa::Error::protocol_error);
                        input_first+=frame.bytes;
                        submitted+=1024;
                        continue;
                    }
                    if (format.codec == Codec::wav) {
                        const auto size = std::min<size_t>(available - available % stride, quantum);
                        if (!size) continue;
                        pending = std::as_bytes(std::span(input).subspan(input_first, size));
                        input_first += size;
                    } else {
                        mp3dec_frame_info_t info{};
                        const int samples = decoder.decode(input.data() + input_first, int(available), info);
                        if (info.frame_bytes <= 0) {
                            if (!remaining) ended = true;
                            else if (available >= 4096) co_return std::unexpected(pxa::Error::protocol_error);
                            continue;
                        }
                        input_first += unsigned(info.frame_bytes);
                        if (!samples) continue;
                        if (info.hz != int(format.rate) || info.channels != format.channels || info.layer != 3)
                            co_return std::unexpected(pxa::Error::unsupported);
                        pending = std::as_bytes(std::span(decoder.pcm, unsigned(samples) * format.channels));
                    }
                }
                auto accepted = speaker.write_pcm(pending.first(std::min<size_t>(pending.size(), quantum)));
                if (!accepted && accepted.error() != pxa::Error::would_block) co_return std::unexpected(accepted.error());
                if (!accepted || !*accepted) { break; }
                submitted += *accepted / stride;
                pending = pending.subspan(*accepted);
            }
            if (aac && ended && !finish_sent) {
                if (const auto finished=pxa_audio_finish_encoded(speaker.handle()); finished)
                    co_return std::unexpected(pxa::Error(finished));
                finish_sent=true;
            }
            if (Clock::now() >= query_at) {
                auto state = co_await speaker.query();
                if (!state) co_return std::unexpected(state.error());
                if (!current(epoch)) break;
                const auto consumed = state->accepted_is_sink_submitted ? state->accepted_samples :
                    state->submitted_samples - state->queued_samples;
                cursor_ms = std::min(total_ms, (pcm_frames + consumed) * 1000 / format.rate);
                display_progress();
                query_at = Clock::now() + std::chrono::milliseconds(100);
                uint32_t encoded_state=PXA_AUDIO_ENCODED_DRAINED;
                if (aac) {
                    const auto result=pxa_audio_encoded_state(speaker.handle(),&encoded_state);
                    if (result) co_return std::unexpected(pxa::Error(result));
                }
                if (ended && !state->queued_samples && (encoded_state & PXA_AUDIO_ENCODED_DRAINED)) {
                    (void)context->log().write(pxa::LogLevel::info, "LOCAL_MUSIC finished samples=" + std::to_string(submitted));
                    co_return true;
                }
            }
            if (current(epoch)) co_await NextTick{*this};
        }
        co_return false;
    }
    pxa::Task<void> pump() {
        const auto epoch = playback_epoch;
        pxa::Directory repeat_root;
        pxa::File repeat_folder;
        media::RepeatDirectory order;
        while (current(epoch)) {
            auto played = co_await stream(track, epoch, cursor_ms);
            if (!current(epoch)) break;
            if (!played) {
                want_play = false;
                report("播放失败", played.error());
                break;
            }
            if (!*played) break;
            std::optional<Track> following;
            if (repeat_mode == media::RepeatMode::folder) {
                auto next = co_await next_track(repeat_root, repeat_folder, order, epoch);
                if (!current(epoch)) break;
                if (repeat_mode == media::RepeatMode::folder) {
                    if (!next) {
                        want_play = false;
                        report("无法继续目录循环", next.error());
                        break;
                    }
                    following = std::move(*next);
                } else {
                    (void)repeat_root.close();
                    (void)repeat_folder.close();
                    order = {};
                }
            }
            if (repeat_mode == media::RepeatMode::off ||
                (repeat_mode == media::RepeatMode::folder && !following)) {
                want_play = false;
                cursor_ms = total_ms;
                status.set("播放结束");
                display_progress();
                break;
            }
            cursor_ms = 0;
            if (following && following->name != track.name) {
                track = std::move(*following);
                total_ms = 0;
                redraw();
            }
            display_progress();
            // Yield between streams so pause/back can interrupt even very short tracks.
            co_await NextTick{*this};
        }
        pump_active = false;
        (void)context->window().keep_screen_on(false);
        transport_label.set(glyph::play);
        co_return pxa::Result<void>{};
    }
    void kick() {
        if (!foreground || !want_play || pump_active) return;
        pump_active = true;
        (void)context->window().keep_screen_on(true);
        status.set("正在打开音乐");
        start_work(pump());
    }
    void toggle() {
        if (want_play) {
            want_play = false;
            ++playback_epoch;
            transport_label.set(glyph::play);
            status.set("已暂停");
        } else {
            if (cursor_ms >= total_ms) cursor_ms = 0;
            want_play = true;
            kick();
        }
    }
    void seek(int64_t delta = 0) {
        if (!total_ms) return;
        cursor_ms = uint64_t(std::clamp(int64_t(cursor_ms) + delta, int64_t{0}, int64_t(total_ms)));
        ++playback_epoch;
        display_progress();
        kick();
    }

    pxa::Result<void> on_start(pxa::Context& ctx, std::span<const std::byte> config) {
        context = &ctx;
        ctx.tasks().on_error(this, [](void* self, pxa::Error error) noexcept {
            auto& app = *static_cast<MusicApp*>(self);
            app.report("操作失败", error);
        });
        (void)ctx.clock().set_period(16);
        return environment.initialize(config);
    }
    void on_foreground(pxa::Context&) {
        foreground = true;
        media::tint_system_bars(background, true);
        if (transfer) { transfer->resume(); return; }
        if (!root && !shelf_busy) {
            shelf_busy = true;
            start_work(choose(true));
        }
    }
    pxa::Result<bool> on_event(pxa::Context&, const pxa::Event& event) {
        pxa_event_t raw{event.service,event.opcode,event.token,
            reinterpret_cast<const uint8_t*>(event.payload.data()),uint32_t(event.payload.size())};
        if(transfer) {
            transfer->event(raw);
            if(event.service==PXA_CLOCK_SERVICE && event.opcode==PXA_CLOCK_TICK)transfer->tick();
            if(transfer_revision!=transfer->revision) {
                transfer_revision=transfer->revision;
                qr_visible.set(!transfer->code.empty());
                share_address.set(transfer->address);
                share_status.set(transfer->code.empty()?transfer->message:"配对码 "+transfer->code);
            } else if(!qr_drawn && !transfer->code.empty() && qr_canvas.mounted()) {
                auto packets=std::make_unique<std::array<CanvasCommands<4000>,4>>();
                size_t packet=0;
                int modules=qrcodegen_getSize(transfer->qr.data())+8;
                int scale=qr_side/modules;
                transfer->draw_qr((qr_side-modules*scale)/2,0,scale,environment.display().get().density_q16,[&](int x,int y,int w,int h,bool white){
                    if((*packets)[packet].bytes_used()+32>4000 && packet+1<packets->size())++packet;
                    (*packets)[packet].rect(x,y,w,h,white?0xffffffff:0x000000ff);
                });
                qr_drawn=bool(qr_canvas.present(std::span{*packets}.first(packet+1)));
            }
        } else if(media::Transfer::orphan(raw))return true;
        auto updated = environment.update(event);
        if (event.service == PXA_CLOCK_SERVICE && event.opcode == PXA_CLOCK_TICK) wake_player();
        kick();
        return updated;
    }
    void on_background(pxa::Context&) {
        foreground = want_play = false;
        if(transfer && !transfer->pause_for_prompt())(void)on_back();
        ++playback_epoch;
        wake_player();
        transport_label.set(glyph::play);
    }
    pxa::BackAction on_back() {
        if(transfer) {
            bool received=transfer->saved!=0;
            if(received)std::memcpy(grant.data(),transfer->destination().data(),grant.size());
            transfer.reset();qr_drawn=false;redraw();
            sharing.set(false);qr_visible.set(false);
            if(received){shelf_busy=true;start_work(adopt_transfer_directory());}
            return pxa::BackAction::stay;
        }
        if (shelf_busy) return pxa::BackAction::stay;
        if (player_open) {
            want_play = player_open = false;
            ++playback_epoch;
            status.set("");
            redraw();
            return pxa::BackAction::stay;
        }
        if (!path.empty()) { go_up(); return pxa::BackAction::stay; }
        return pxa::BackAction::close;
    }

    pxa::Task<void> adopt_transfer_directory() {
        (void)co_await context->storage().set(grant_key,grant);
        auto result=co_await open_directory(true,true);
        shelf_busy=false;
        if(!result)report("无法打开接收目录",result.error());
        redraw();co_return pxa::Result<void>{};
    }
    auto item(unsigned index) {
        const bool visible = index < std::min(page_size, count);
        std::string label = visible && entries[index].info.kind == pxa::FileKind::directory ? "›  " : "♫  ";
        if (visible) label += entries[index].bytes;
        return FileButton(std::move(label), [this,index] { open_entry(index); }).visible(visible)
            .background(panel).padding(Padding{12_dp, 0_dp, 12_dp, 0_dp}).height(36_dp).fill();
    }
    auto view() {
        return SafeArea(environment.display(), When(sharing, [this] {
            return Column(Row(Text("局域网传输").font(Font::title).rgba(ink).grow(),
                       toolbar_button(glyph::done, [this]{(void)on_back();})).fill(),
                   Canvas(qr_canvas,qr_side,qr_side).visible(qr_visible),
                   Text(share_address).rgba(ink),Text(share_status).rgba(accent))
                .gap(6_dp).padding(10_dp).background(background).fill().fill_height();
        }, [this] { return Refresh(revision, [this] {
            std::string directory_name = path.empty() ? "音乐目录" : path.substr(path.rfind('/') + 1);
            return Column(
                Row(Text("本地音乐").rgba(ink).font(Font::title).grow(),
                    toolbar_button(glyph::upload, [this]{
                        if(transfer){(void)on_back();return;}
                        if(shelf_busy)return;
                        transfer=std::make_unique<media::Transfer>([](std::string_view n){return codec(n)!=Codec::none;}, ".mp3,.wav,.aac");
                        qr_drawn=false;transfer_revision=0;sharing.set(true);
                        share_address.set("");share_status.set(transfer->message);
                    }).visible(!player_open),
                    toolbar_button(glyph::folder, [this] {
                        if (!shelf_busy) { shelf_busy = true; start_work(choose(false)); }
                    }).background(panel).rgba(ink).visible(!player_open && !transfer)).gap(8_dp).fill(),
                Text(status).visible(!transfer).font(Font::caption).rgba(muted).fill(),
                Column(
                    Row(toolbar_button(glyph::up, [this] { go_up(); }).visible(!path.empty()),
                        Text(directory_name).rgba(muted).grow()).gap(8_dp).fill(),
                    Scroll(Column(item(0),item(1),item(2),item(3),item(4),item(5)).gap(4_dp).fill()).grow().fill(),
                    Row(toolbar_button(glyph::back, [this] { if (page) browse(page - 1, true); }).visible(page != 0),
                        Text("第 " + std::to_string(page + 1) + " 页").rgba(muted).grow(),
                        toolbar_button(glyph::next, [this] { if (count > page_size) browse(page + 1, false); }).visible(count > page_size)
                    ).gap(8_dp).fill()
                ).gap(6_dp).fill().grow().visible(!transfer && !player_open && bool(root)),
                Column(
                    Text(track.name).font(Font::body).rgba(ink).text_align(TextAlign::center).fill().height(28_dp),
                    Progress(progress,0,1000).fill(),
                    Text(elapsed).font(Font::caption).rgba(muted).text_align(TextAlign::center).fill(),
                    Row(action_button("-15 秒", [this] { seek(-15000); }).grow(),
                        action_button(transport_label, [this] { toggle(); }).font(Font::icon).background(accent).rgba(background).grow(),
                        action_button("+15 秒", [this] { seek(15000); }).grow()
                    ).gap(8_dp).fill(),
                    Row(action_button(glyph::back, [this] { (void)on_back(); }).font(Font::icon).background(panel).rgba(ink).grow(),
                        action_button(repeat_label, [this] { change_repeat_mode(); }).background(panel).rgba(ink).grow()
                    ).gap(8_dp).fill()
                ).gap(8_dp).fill().grow().visible(player_open)
            ).gap(10_dp).padding(12_dp).background(background).fill().fill_height();
        }); }).fill_height()).background(background).fill().fill_height();
    }
};
} // namespace local_music

PXA_APPLICATION(local_music::MusicApp)
