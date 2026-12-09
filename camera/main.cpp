// SPDX-License-Identifier: Apache-2.0
#include "matroska.hpp"
#include "video_output.hpp"
#include "preview_geometry.hpp"
#include "camera_profiles.hpp"
#include <opus.h>
#include <pxa-ext/peripherals.hpp>
#include <pxa_ext/vision_frame.h>
#include <pxa/canvas.hpp>
#include <pxa/ui_environment.hpp>
#include <pxa/ui_layout.hpp>
#include <pxa/ui_refresh.hpp>
#include <chrono>
#include <vector>
#include <cstdio>
#include <optional>
#include <charconv>
#include <variant>

using namespace pxa::ui;
using namespace pxa::ui::literals;
namespace ports = pxa::ext::peripherals;
using Clock = std::chrono::steady_clock;

// Only the active control layout lives in each Refresh page. The viewfinder
// is mounted independently and remains alive through all page transitions.
template<class... Views> class CameraControls {
public:
    static constexpr Capacity capacity = [] {
        Capacity result{};
        for (const auto c : std::array{capacity_of<Views>...}) {
            result.nodes=std::max(result.nodes,c.nodes);
            result.bindings=std::max(result.bindings,c.bindings);
            result.handlers=std::max(result.handlers,c.handlers);
            result.dynamic=std::max(result.dynamic,c.dynamic);
            result.refs=std::max(result.refs,c.refs);
            result.gestures=std::max(result.gestures,c.gestures);
        }
        return result;
    }();
    template<size_t Index, class View>
    CameraControls(std::in_place_index_t<Index> index, View view) : view_(index,std::move(view)) {}
    template<class Owner> bool render(Owner& owner, uint32_t parent) {
        return std::visit([&](auto& view) { return view.render(owner,parent); },view_);
    }
private:
    std::variant<Views...> view_;
};

struct CameraApp {
    Environment<> environment;
    State<std::string> status{"正在读取摄像头档位"}, profile_label{"摄像头"};
    State<uint32_t> layout_revision{0};
    State<bool> chrome{true};
    State<std::string> shutter_label{""}, page_label{"1 / 1"};
    State<std::string> album_title{"相册"}, audio_label{"录音 · 开"};
    State<std::string> orientation_label{"横屏"};
    bool portrait_capture = false;
    std::optional<bool> window_portrait;
    std::optional<pxa::WindowMetrics> window_metrics;
    enum class BackTarget { none, camera, gallery };
    BackTarget pending_back = BackTarget::none;
    bool gallery = false, gallery_reload = false;
    struct AlbumItem {
        std::string name;
        uint32_t sequence=0, duration=0;
        uint64_t size=0;
        std::optional<pxa::Asset> thumbnail;
    };
    std::array<AlbumItem,6> items{};
    size_t item_count=0, page_size=6;
    uint32_t grid_anchor=0, grid_page=0;
    bool grid_newer=false, grid_has_older=false, grid_has_newer=false;
    int grid_columns=3, grid_rows=2, tile_width=70, tile_height=50, grid_x=6, grid_y=60;
    int safe_x=0, safe_y=0, safe_width=240, safe_height=200;
    std::optional<pxa::Asset> album_thumbnail;
    pxa::input::PointerCapture pointer;
    int pointer_x=0, pointer_y=0;
    bool album = false, video_mode = false, album_video = false, loading = false, playing = false;
    uint32_t media_sequence = 0, media_epoch = 0, media_total = 0, older_media = 0, newer_media = 0;
    uint32_t loading_epoch = 0;
    uint32_t playback_offset = 224, playback_index = 0;
    uint64_t media_size = 0, read_cookie = 0;
    std::string media_name;
    struct DeleteTarget {
        std::string name;
        uint32_t sequence=0;
        uint64_t size=0;
        bool video=false;
        uint32_t epoch=0;
    };
    std::optional<DeleteTarget> delete_target;
    State<std::string> delete_name{""};
    bool deleting=false;
    pxa::File playback_file;
    std::array<std::byte, 24+pxa::AudioCapture::max_packet_bytes> read_packet{};
    std::array<std::byte, pxa::AudioCapture::max_packet_bytes> read_body{};
    camera_media::MovieInfo movie;
    camera_media::VideoOutput video_output;
    uint64_t playback_file_position = UINT64_MAX, playback_cache_offset = 0;
    size_t playback_cache_bytes = 0;
    std::unique_ptr<std::byte[]> playback_cache;
    static constexpr size_t playback_cache_capacity=32768;
    Clock::time_point playback_due{};
    CanvasRef canvas;
    CanvasCommands<2048> commands;
    std::optional<pxa::Asset> image;
    std::array<ports::PortInfo, PXA_PERIPHERALS_MAX_PORTS> available{};
    std::array<ports::CameraProfile, PXA_CAMERA_MAX_PROFILES> profiles{};
    // Reserve space before each JPEG for its Matroska block header.
    std::vector<std::byte> bytes;
    std::span<std::byte> frame_data() { return std::span(bytes).subspan(32,bytes.size()-40); }
    ports::PortInfo camera_info{};
    ports::Port port;
    pxa::Permission permission;
    pxa::File video_file;
    std::unique_ptr<std::byte[]> recording_buffer;
    camera_media::Video video;
    static constexpr size_t mjpeg_recording_buffer = 64 * 1024;
    static constexpr size_t h264_recording_buffer = 512 * 1024;
    static constexpr size_t recording_write_chunk = 32 * 1024;
    size_t recording_buffer_capacity = 0, recording_buffer_size = 0, recording_buffer_head = 0;
    std::optional<pxa::Error> recording_write_error;
    pxa::AudioCapture microphone;
    pxa::Permission microphone_permission, playback_permission;
    std::optional<pxa::AudioSession> speaker;
    OpusDecoder* playback_decoder = nullptr;
    uint64_t playback_timestamp_ms=0, playback_anchor_ms=0;
    bool record_sound = true, audio_running = false;
    std::optional<pxa::Error> recording_audio_error;
    std::array<std::byte,pxa::AudioCapture::max_packet_bytes> microphone_packet{};
    std::array<opus_int16,960> microphone_pcm{};
    std::array<std::byte,65536> audio_queue{};
    size_t audio_queue_head = 0, audio_queue_size = 0;
    std::array<std::byte,3208> audio_chunk{};
    std::string video_name;
    pxa::Context* context = nullptr;
    size_t profile_count = 0, selected = 0, photo_profile = 0, video_profile = 0;
    size_t active_frame_limit = PXA_VISION_MAX_JPEG;
    static constexpr uint32_t legacy_viewing_jpeg_limit = 512u * 1024u;
    uint32_t viewing_jpeg_limit = legacy_viewing_jpeg_limit;
    uint32_t next_photo = 1, next_video = 1, measured_frames = 0;
    uint32_t captured_audio_samples=0, recorded_frame_offset=0;
    uint32_t recording_status_seconds=UINT32_MAX;
    bool foreground = true, discovering = false, running = false;
    bool preview = false, photograph = false, record = false, restart = false, dirty = true;
    bool native_preview = true, saving_photo = false;
    bool fast_record_preview = false, record_preview_pending = false;
    bool preview_ready = false, recovering_profile = false;
    std::array<uint32_t,2> last_ready_profile{};
    bool thumbnail_loading = false;
    size_t active_profile = 0;
    uint64_t capture_us=0,storage_us=0,preview_us=0,video_timestamp_ms=0;
    uint64_t paint_us=0;
    uint32_t paint_calls=0;
    int width = 240, height = 120;
    uint32_t density_q16=65536;
    Clock::time_point measured_at{}, video_started{}, next_record_preview{};
    struct AlbumLoad {
        CameraApp& app;
        uint32_t epoch;
        ~AlbumLoad() {
            if (app.loading_epoch==epoch) app.loading=false;
        }
    };

    void log(std::string_view message) { (void)context->log().write(pxa::LogLevel::info, message); }
    void fail(pxa::Error error) {
        if (delete_target || deleting) { delete_target.reset(); ++media_epoch; }
        port.reset(); permission.reset(); video_file.close();
        recording_buffer.reset(); close_microphone(); speaker.reset();
        (void)context->window().keep_screen_on(foreground);
        running = discovering = preview = photograph = record = restart = preview_ready = recovering_profile = false;
        loading = playing = false; playback_file.close(); video_output.reset();
        if (album && !gallery) chrome.set(true);
        refresh();
        if (foreground) {
            switch (error) {
                case pxa::Error::denied: status.set("请允许摄像头权限"); break;
                case pxa::Error::unsupported: status.set("设备暂不支持此功能"); break;
                case pxa::Error::unavailable: status.set("摄像头未就绪，请换较低档位"); break;
                case pxa::Error::resource_limit: status.set("内存暂时不足，请重试或降低画质"); break;
                case pxa::Error::quota_exceeded: status.set("存储空间不足，请检查剩余容量"); break;
                case pxa::Error::protocol_error: status.set("照片或视频格式无效"); break;
                case pxa::Error::limit_exceeded: status.set("文件较大，暂时无法查看"); break;
                case pxa::Error::cancelled: status.set("操作已取消，可重新打开"); break;
                default: status.set("操作失败 " + std::to_string(int(error))); break;
            }
        }
        if (album && gallery) page_label.set("读取失败");
        shutter_label.set(album && album_video ? "播放" : "");
        log("Camera error: " + std::to_string(int(error)));
    }
    void show_profile() {
        const auto& profile=profiles[selected];
        std::string text="画质 · ";
        text += profile.width ? std::to_string(profile.width)+"×"+std::to_string(profile.height) : "原生";
        if ((profile.width == 1920 && profile.height == 1080) || (profile.width == 1080 && profile.height == 1920))
            text = profile.quality >= 80 ? "1080p · 高清" : "1080p · 流畅";
        if (video_mode) text += profile.encoding == PXA_VISION_H264 ? " · H.264" : " · MJPEG";
        if (profile_count>1) text += " ▾";
        profile_label.set(std::move(text));
    }
    auto profile_span() const { return std::span(profiles.data(), profile_count); }
    void orient_profiles(bool portrait) {
        if (record || video_file) return; // A Matroska track keeps one extent.
        portrait_capture = portrait;
        orientation_label.set(portrait ? "竖屏" : "横屏");
        if (!profile_count) return;
        const auto previous = selected;
        auto photo = camera_profiles::orient(profile_span(), photo_profile, portrait);
        auto video = camera_profiles::orient(profile_span(), video_profile, portrait);
        if (photo) photo_profile = *photo;
        if (video) video_profile = *video;
        selected = video_mode ? video_profile : photo_profile;
        show_profile();
        if (!(video_mode ? video : photo)) status.set("设备未提供此方向的拍摄档位");
        if (selected != previous && running) switch_preview();
    }
    void toggle_orientation() {
        if (delete_target || deleting) return;
        if (record || video_file || photograph) { status.set("请先结束拍摄"); return; }
        const bool portrait = !portrait_capture;
        if (window_metrics && !camera_profiles::supports_window_orientation(window_metrics->native_width,
            window_metrics->native_height, window_metrics->supported_rotations, portrait)) {
            status.set("设备界面不支持此方向"); return;
        }
        auto changed = context->window().request_orientation(portrait ?
            pxa::OrientationPreference::portrait : pxa::OrientationPreference::landscape);
        if (!changed) { status.set("设备不支持界面旋转"); return; }
        window_portrait = portrait;
        orient_profiles(portrait);
        refresh();
    }
    void on_window_changed(const pxa::WindowMetrics& metrics) {
        window_metrics = metrics;
        // Square windows keep their angle and the user's capture preference.
        if (metrics.logical_width == metrics.logical_height) return;
        window_portrait = metrics.logical_height > metrics.logical_width;
        if (!record && !video_file && !photograph) orient_profiles(*window_portrait);
        dirty = true;
    }
    pxa::Task<void> read_window() {
        auto metrics = co_await context->window().snapshot(true);
        if (metrics) on_window_changed(*metrics);
        co_return pxa::Result<void>{}; // Older Window services remain usable.
    }
    pxa::Task<void> discover() {
        const auto old_id = profile_count ? profiles[selected].id : 0;
        auto folder = co_await context->fs().stat("album");
        if (!folder) {
            if (folder.error() != pxa::Error::not_found) co_return std::unexpected(folder.error());
            if (auto made = co_await context->fs().make_directory("album"); !made) co_return made;
        }
        auto timing = co_await context->clock().configure(16000);
        if (!timing) co_return std::unexpected(timing.error());
        auto client = co_await ports::open(*context);
        if (!client) co_return std::unexpected(client.error());
        if (client->version_minor() < 5) co_return std::unexpected(pxa::Error::unsupported);
        auto count = co_await client->list(available);
        if (!count) co_return std::unexpected(count.error());
        size_t index = 0;
        while (index < *count && (available[index].kind != PXA_PERIPHERALS_VISION ||
            available[index].scope() != "camera.jpeg" || !available[index].available())) ++index;
        if (index == *count) co_return std::unexpected(pxa::Error::unsupported);
        camera_info = available[index];
        auto total = co_await client->camera_profiles(camera_info, profiles);
        if (!total) co_return std::unexpected(total.error());
        profile_count = *total; selected = 0;
        for (size_t i = 0; i < profile_count; ++i) if (profiles[i].is_default()) selected = i;
        // Prefer the explicit HD photo profile; keep the board default usable
        // by older clients that open parameter zero without profile discovery.
        for (size_t i = 0; i < profile_count; ++i)
            if (profiles[i].width == 1920 && profiles[i].height == 1080 && profiles[i].quality >= 80) selected = i;
        viewing_jpeg_limit = std::max(legacy_viewing_jpeg_limit, PXA_VISION_JPEG_LIMIT(client->version_minor()));
        photo_profile = video_profile = selected;
        for (size_t i = 0; i < profile_count; ++i)
            if (profiles[i].width == 1920 && profiles[i].height == 1080 && profiles[i].quality <= 65)
                video_profile = i;
        for (size_t i = 0; i < profile_count; ++i) {
            if (profiles[i].encoding == PXA_VISION_H264) video_profile = i;
            if (profiles[i].id == old_id && !video_mode && profiles[i].encoding == PXA_VISION_JPEG) photo_profile = i;
        }
        for (size_t i = 0; i < profile_count && video_mode; ++i)
            if (profiles[i].id == old_id) video_profile = i;
        selected = video_mode ? video_profile : photo_profile;
        orient_profiles(portrait_capture);
        show_profile(); discovering = false;
        if (foreground && !album) { preview=true; start(); }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> write_all(pxa::File& file, std::span<const std::byte> input) {
        const auto deadline = Clock::now() + std::chrono::seconds(30);
        auto yield_at = Clock::now() + std::chrono::milliseconds(8);
        while (!input.empty()) {
            // FAT/SD benefits from multi-sector writes. Avoid an event round
            // trip after every 4 KiB of an otherwise ready JPEG stream.
            auto written = file.write(input.first(std::min(input.size(), size_t(32768))));
            if (written) {
                if (!*written || *written > input.size()) co_return std::unexpected(pxa::Error::io_error);
                input = input.subspan(*written);
            } else if (written.error() != pxa::Error::would_block) {
                co_return std::unexpected(written.error());
            }
            if (Clock::now() > deadline) co_return std::unexpected(pxa::Error::timed_out);
            if (!input.empty() && (!written || Clock::now() >= yield_at)) {
                if (auto yielded = co_await context->clock().yield(); !yielded) co_return yielded;
                yield_at = Clock::now() + std::chrono::milliseconds(8);
            }
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<std::string> filename(bool movie) {
        auto& sequence = movie ? next_video : next_photo;
        if (!sequence) co_return std::unexpected(pxa::Error::limit_exceeded);
        // The first capture after launch may follow thousands of adjacent
        // files. Bracket a free number, then narrow it without overwriting
        // an unchecked name, including AVI files from older releases.
        uint32_t candidate=sequence;
        uint64_t occupied=uint64_t(candidate)-1, free=0, step=1;
        for (;;) {
            char name[48];
            std::snprintf(name,sizeof(name),movie ? "album/video-%06u.mkv" : "album/photo-%06u.jpg",unsigned(candidate));
            auto exists=co_await context->fs().stat(name);
            if (!exists && exists.error()==pxa::Error::not_found && movie) {
                std::string legacy(name);
                legacy.replace(legacy.size()-3,3,"avi");
                exists=co_await context->fs().stat(legacy);
            }
            if (!exists && exists.error()!=pxa::Error::not_found) co_return std::unexpected(exists.error());
            if (exists) occupied=candidate;
            else free=candidate;
            if (free && free==occupied+1) {
                sequence=uint32_t(free+1);
                std::snprintf(name,sizeof(name),movie ? "album/video-%06u.mkv" : "album/photo-%06u.jpg",unsigned(free));
                co_return std::string(name);
            }
            if (free) candidate=uint32_t(occupied+(free-occupied)/2);
            else {
                if (candidate==UINT32_MAX) co_return std::unexpected(pxa::Error::limit_exceeded);
                candidate=uint32_t(std::min<uint64_t>(UINT32_MAX,occupied+step));
                step*=2;
            }
        }
    }
    struct CameraFrame {
        size_t size;
        uint64_t capture_us;
    };
    pxa::Task<CameraFrame> read_frame(ports::FrameStream source, bool h264, bool with_header) {
        // Preview-only sessions do not reserve a full-resolution JPEG buffer.
        if (bytes.size() != active_frame_limit + 72) bytes.resize(active_frame_limit + 72);
        const auto deadline = Clock::now() + std::chrono::seconds(20);
        std::array<std::byte,PXA_VISION_HEADER_BYTES> header;
        size_t header_used = with_header ? 0 : header.size();
        pxa_vision_frame_info_t metadata{};
        size_t received = 0;
        auto yield_at = Clock::now() + std::chrono::milliseconds(8);
        while (!with_header || !metadata.size || received < metadata.size) {
            std::byte extra{};
            const bool reading_header = header_used < header.size();
            auto target = reading_header ? std::span<std::byte>(header).subspan(header_used) :
                received < active_frame_limit ? frame_data().subspan(received, active_frame_limit-received) : std::span(&extra, 1);
            auto part = source.read(target);
            if (part) {
                if (!*part) break;
                if (*part > target.size()) co_return std::unexpected(pxa::Error::protocol_error);
                if (reading_header) {
                    header_used += *part;
                    if (header_used == header.size() &&
                        (!pxa_vision_decode(reinterpret_cast<const uint8_t*>(header.data()), &metadata) ||
                         metadata.format != PXA_VISION_H264 || metadata.size > active_frame_limit))
                        co_return std::unexpected(pxa::Error::protocol_error);
                } else {
                    if (*part > active_frame_limit - received) co_return std::unexpected(pxa::Error::limit_exceeded);
                    received += *part;
                }
            } else if (part.error() != pxa::Error::would_block) {
                co_return std::unexpected(part.error());
            }
            if (Clock::now() > deadline) co_return std::unexpected(pxa::Error::timed_out);
            if (!part || Clock::now() >= yield_at) {
                if (auto yielded = co_await context->clock().yield(); !yielded) co_return std::unexpected(yielded.error());
                yield_at = Clock::now() + std::chrono::milliseconds(8);
            }
        }
        if (!received || (with_header && received != metadata.size))
            co_return std::unexpected(pxa::Error::protocol_error);
        if (!h264) {
            const auto dimensions = camera_media::jpeg_size(frame_data().first(received));
            if (!dimensions.width || !dimensions.height) co_return std::unexpected(pxa::Error::protocol_error);
        }
        co_return CameraFrame{received,metadata.monotonic_us};
    }
    pxa::Task<std::string> write_photo(std::span<const std::byte> jpeg) {
        auto name = co_await filename(false);
        if (!name) co_return std::unexpected(name.error());
        auto file = co_await context->fs().open("photo.tmp", pxa::OpenMode::write | pxa::OpenMode::create | pxa::OpenMode::truncate);
        if (!file) co_return std::unexpected(file.error());
        auto written = co_await write_all(*file,jpeg);
        auto closed = file->close();
        if (!written || !closed) {
            (void)co_await context->fs().remove("photo.tmp");
            co_return std::unexpected(!written ? written.error() : closed.error());
        }
        if (auto committed=co_await context->fs().rename("photo.tmp",*name); !committed) {
            (void)co_await context->fs().remove("photo.tmp");
            co_return std::unexpected(committed.error());
        }
        co_return std::move(*name);
    }
    pxa::Task<void> save_photo(std::vector<std::byte> snapshot,size_t size) {
        struct Guard { bool& active; ~Guard() { active=false; } } guard{saving_photo};
        const auto jpeg=std::span(snapshot).subspan(32,size);
        const auto dimensions=camera_media::jpeg_size(jpeg);
        auto saved=co_await write_photo(jpeg);
        if (bytes.empty()) bytes=std::move(snapshot);
        if (!saved) {
            if (foreground && !album) status.set("照片保存失败，请检查可用空间");
            log("Camera photo save error: "+std::to_string(int(saved.error())));
            co_return pxa::Result<void>{};
        }
        log("Camera photo saved: " + *saved + " bytes=" + std::to_string(size) +
            " width=" + std::to_string(dimensions.width) + " height=" + std::to_string(dimensions.height));
        if (foreground && !album && !video_mode) {
            status.set(size<=viewing_jpeg_limit ? "照片已保存" : "照片已保存，文件较大暂时无法查看");
            if (size<=viewing_jpeg_limit && !photograph) {
                auto thumbnail=co_await make_thumbnail(*saved,size,false);
                if (thumbnail && foreground && !album && !video_mode) { album_thumbnail.emplace(std::move(*thumbnail)); refresh(); }
            }
        }
        co_return pxa::Result<void>{};
    }
    pxa::ImageDecodeOptions image_options() const {
        return {.max_width=320, .max_height=320, .max_pixels=102400,
            .max_encoded_bytes=viewing_jpeg_limit, .formats=pxa::ImageFormats::jpeg};
    }
    void close_microphone() {
        (void)microphone.close();

    }
    pxa::Task<void> capture_sound() {
        struct Guard { bool& active; ~Guard() { active=false; } } guard{audio_running};
        while (microphone && foreground) {
            for (unsigned i=0;i<64;++i) {
                auto count=microphone.read(microphone_packet);
                if (!count && count.error()==pxa::Error::would_block) break;
                if (!count || !*count || *count>microphone_packet.size() || *count+2>audio_queue.size()-audio_queue_size) {
                    recording_audio_error=count ? pxa::Error::resource_limit : count.error(); break;
                }
                const auto append=[this](std::byte byte) {
                    audio_queue[(audio_queue_head+audio_queue_size)%audio_queue.size()]=byte; ++audio_queue_size;
                };
                append(std::byte(*count));append(std::byte(*count>>8));
                for (auto byte:std::span(microphone_packet).first(*count)) append(byte);
                captured_audio_samples+=uint32_t(microphone.frame_ms())*16;
            }
            if (recording_audio_error) { record=false; break; }
            // Drain already captured packets before closing a stopped recording.
            if (!record) break;
            if (auto yielded=co_await context->clock().yield(); !yielded) {
                recording_audio_error=yielded.error(); record=false; break;
            }
        }
        close_microphone();
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> open_recording_sound() {
        audio_queue_head=audio_queue_size=0; captured_audio_samples=0; recording_audio_error.reset();
        if (!record_sound) co_return pxa::Result<void>{};
        auto grant=co_await context->permissions().acquire("audio.capture","microphone");
        if (!grant) { log("Camera microphone unavailable: "+std::to_string(int(grant.error()))); co_return pxa::Result<void>{}; }
        microphone_permission=std::move(*grant);
        auto opened=co_await context->capture().open(microphone_permission);
        if (!opened) { log("Camera microphone unavailable: "+std::to_string(int(opened.error()))); co_return pxa::Result<void>{}; }
        microphone=std::move(*opened);
        video.audio=true;
        co_return pxa::Result<void>{};
    }
    pxa::Result<void> drain_recording_chunk() {
        const auto count=std::min({recording_buffer_size,recording_buffer_capacity-recording_buffer_head,recording_write_chunk});
        auto written=video_file.write({recording_buffer.get()+recording_buffer_head,count});
        if (!written || !*written || *written>count) {
            const auto error=written ? pxa::Error::io_error : written.error();
            if (error!=pxa::Error::would_block) recording_write_error=error;
            return std::unexpected(error);
        }
        recording_buffer_head=(recording_buffer_head+*written)%recording_buffer_capacity;
        recording_buffer_size-=*written;
        return {};
    }
    // Stop as soon as the current frame fits. The event loop drains full
    // 32 KiB batches between captures and leaves short tails for finalization.
    pxa::Task<void> flush_recording(size_t keep=0) {
        auto last_progress=Clock::now();
        while (recording_buffer_size>keep) {
            auto result=drain_recording_chunk();
            if (result) last_progress=Clock::now();
            else if (result.error()!=pxa::Error::would_block) co_return result;
            else if (Clock::now()-last_progress>std::chrono::seconds(30)) {
                recording_write_error=pxa::Error::timed_out;
                co_return std::unexpected(*recording_write_error);
            }
            if (recording_buffer_size>keep) {
                if (auto yielded=co_await context->clock().yield(); !yielded) co_return yielded;
            }
            if (recording_write_error) co_return std::unexpected(*recording_write_error);
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> write_recording(std::span<const std::byte> chunk) {
        if (recording_write_error) co_return std::unexpected(*recording_write_error);
        const auto keep=recording_buffer_capacity-std::min(chunk.size(),recording_buffer_capacity);
        if (recording_buffer_size>keep) {
            if (auto flushed=co_await flush_recording(keep); !flushed) co_return flushed;
        }
        if (!recording_buffer || chunk.size()>recording_buffer_capacity) {
            auto written=co_await write_all(video_file,chunk);
            if (!written) recording_write_error=written.error();
            co_return written;
        }
        const auto tail=(recording_buffer_head+recording_buffer_size)%recording_buffer_capacity;
        const auto first=std::min(chunk.size(),recording_buffer_capacity-tail);
        std::memcpy(recording_buffer.get()+tail,chunk.data(),first);
        if (first<chunk.size()) std::memcpy(recording_buffer.get(),chunk.data()+first,chunk.size()-first);
        recording_buffer_size+=chunk.size();
        co_return pxa::Result<void>{};
    }
    bool recording_has_space(uint32_t chunk_bytes) {
        if (video.movie_bytes<=UINT32_MAX-camera_media::mkv_header_bytes-chunk_bytes) return true;
        record=false; status.set("本段已达文件格式上限"); return false;
    }
    pxa::Task<void> append_sound(uint64_t until_ms=UINT64_MAX) {
        while (audio_queue_size>=2 && uint64_t(video.audio_samples)/16<=until_ms) {
            const auto at=[this](size_t i) { return audio_queue[(audio_queue_head+i)%audio_queue.size()]; };
            const auto size=std::to_integer<unsigned>(at(0))+(std::to_integer<unsigned>(at(1))<<8);
            if (!size || size>microphone_packet.size() || size+2>audio_queue_size) co_return std::unexpected(pxa::Error::protocol_error);
            const auto header=camera_media::mkv_block_header(2,uint64_t(video.audio_samples)/16,size);
            if (!recording_has_space(uint32_t(header.size()+size))) co_return pxa::Result<void>{};
            std::copy(header.begin(),header.end(),audio_chunk.begin());
            for (size_t i=0;i<size;++i) audio_chunk[header.size()+i]=at(2+i);
            if (auto written=co_await write_recording(std::span(audio_chunk).first(header.size()+size)); !written) co_return written;
            audio_queue_head=(audio_queue_head+2+size)%audio_queue.size(); audio_queue_size-=2+size;
            video.movie_bytes+=uint32_t(header.size()+size); video.audio_samples+=uint32_t(microphone.frame_ms())*16;
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> append_video(CameraFrame frame, const ports::CameraProfile& profile) {
        size_t size = frame.size;
        const bool h264 = profile.encoding == PXA_VISION_H264;
        const auto dimensions = h264 ? camera_media::Size{profile.width, profile.height} :
            camera_media::jpeg_size(frame_data().first(size));
        camera_media::AvcConfig config;
        bool key = true;
        if (h264) {
            size = camera_media::avc_sample(frame_data(), size, video_file ? video.avc : config, key);
            if (!size) co_return std::unexpected(pxa::Error::protocol_error);
        }
        if (!video_file) {
            auto name=co_await filename(true);
            if (!name) { recording_write_error=name.error(); co_return std::unexpected(name.error()); }
            video_name=std::move(*name);
            auto file=co_await context->fs().open("video.tmp",pxa::OpenMode::read | pxa::OpenMode::write | pxa::OpenMode::create | pxa::OpenMode::truncate);
            if (!file) { recording_write_error=file.error(); co_return std::unexpected(file.error()); }
            video_file=std::move(*file); video={}; video.size=dimensions; video.avc=config;
            recording_write_error.reset(); recording_buffer_head=recording_buffer_size=0;
            recording_buffer_capacity=0;
            if (native_preview) {
                // Compressed AVC lets a single bounded buffer absorb several
                // seconds of video and audio before a slow SD transaction.
                size_t capacity=h264 ? h264_recording_buffer : mjpeg_recording_buffer;
                recording_buffer.reset(new(std::nothrow) std::byte[capacity]);
                if (!recording_buffer && h264) {
                    capacity=mjpeg_recording_buffer;
                    recording_buffer.reset(new(std::nothrow) std::byte[capacity]);
                }
                if (recording_buffer) recording_buffer_capacity=capacity;
            }
            if (auto opened=co_await open_recording_sound(); !opened) co_return opened;
            const auto header=camera_media::mkv_header(video);
            if (auto written=co_await write_recording(header); !written) co_return written;
            video_started=Clock::now();
            video_timestamp_ms=0;
            recording_status_seconds=UINT32_MAX;
            if (video.audio && record && foreground) {
                audio_running=true;
                if (auto task=context->tasks().start(capture_sound()); !task) { audio_running=false; co_return task; }
            }
        }
        if (video.size.width!=dimensions.width || video.size.height!=dimensions.height)
            co_return std::unexpected(pxa::Error::protocol_error);
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-video_started).count();
        uint64_t timestamp = uint64_t(elapsed);
        if (frame.capture_us) {
            const auto origin = std::chrono::duration_cast<std::chrono::microseconds>(video_started.time_since_epoch()).count();
            const auto capture_elapsed = frame.capture_us > uint64_t(origin) ? (frame.capture_us - uint64_t(origin))/1000 : 0;
            timestamp = std::max(capture_elapsed, video.frames ? video_timestamp_ms + 1 : 0);
        }
        if (auto written=co_await append_sound(timestamp); !written) co_return written;
        const auto header=camera_media::mkv_block_header(1,timestamp,uint32_t(size),key);
        recorded_frame_offset=camera_media::mkv_header_bytes+video.movie_bytes+camera_media::mkv_block_header_bytes;
        const uint32_t chunk_bytes=uint32_t(header.size()+size);
        if (!recording_has_space(chunk_bytes)) co_return pxa::Result<void>{};
        std::copy(header.begin(),header.end(),bytes.begin()+32-header.size());
        if (auto written=co_await write_recording(std::span(bytes).subspan(32-header.size(),chunk_bytes)); !written) co_return written;
        video_timestamp_ms=timestamp;
        ++video.frames; video.movie_bytes+=chunk_bytes; video.max_frame=std::max(video.max_frame,uint32_t(size));
        const auto seconds=uint32_t(elapsed/1000);
        if (seconds!=recording_status_seconds) {
            recording_status_seconds=seconds;
            char timer[64];
            std::snprintf(timer,sizeof(timer),"录像 %02u:%02u · %s",unsigned(seconds/60),unsigned(seconds%60),video.audio ? "有声" : "无声");
            status.set(timer);
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> finish_video() {
        if (!video_file) co_return pxa::Result<void>{};
        record=false;
        while (audio_running) { if (auto yielded=co_await context->clock().yield(); !yielded) co_return yielded; }
        close_microphone();
        port.reset(); restart=foreground && preview && !album;
        status.set("正在保存视频");
        video.elapsed_us=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-video_started).count();
        if (!recording_write_error) {
            if (auto written=co_await append_sound(); !written) recording_write_error=written.error();
        }
        if (!recording_write_error) {
            if (auto flushed=co_await flush_recording(); !flushed) recording_write_error=flushed.error();
        }
        recording_buffer.reset(); recording_buffer_capacity=recording_buffer_size=0;
        if (recording_write_error) co_return std::unexpected(*recording_write_error);
        const auto footer=camera_media::mkv_footer(video);
        if (auto written=co_await write_all(video_file,footer.data()); !written) co_return written;
        const uint64_t file_bytes=camera_media::mkv_header_bytes+video.movie_bytes+footer.size;
        if (auto closed=video_file.close(); !closed) co_return closed;
        if (!video.frames) { (void)co_await context->fs().remove("video.tmp"); co_return pxa::Result<void>{}; }
        if (auto committed=co_await context->fs().rename("video.tmp",video_name); !committed) co_return committed;
        if (!video.avc.size) {
            auto thumbnail=co_await make_thumbnail(video_name,file_bytes,true);
            if (thumbnail) album_thumbnail.emplace(std::move(*thumbnail));
        }
        status.set(recording_audio_error ? "录音中断，片段已保存" : "视频已保存"); refresh();
        log("Camera video saved: "+video_name+" frames="+std::to_string(video.frames)+
            " bytes="+std::to_string(file_bytes)+" duration_us="+std::to_string(video.elapsed_us)+
            " audio_samples="+std::to_string(video.audio_samples)+" captured_samples="+std::to_string(captured_audio_samples));
        log("Camera record timing: capture_us="+std::to_string(capture_us)+" storage_us="+std::to_string(storage_us)+" preview_us="+std::to_string(preview_us));
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> show_preview(ports::Client& client, uint32_t offset=0, uint32_t size=0) {
        const auto deadline=Clock::now()+std::chrono::seconds(20);
        while (native_preview) {
            auto prepared=co_await client.preview(port);
            if (prepared) { image.emplace(std::move(*prepared)); dirty=true; co_return pxa::Result<void>{}; }
            if (prepared.error()==pxa::Error::unsupported) { native_preview=false; break; }
            if (prepared.error()!=pxa::Error::would_block && prepared.error()!=pxa::Error::busy)
                co_return std::unexpected(prepared.error());
            if (!foreground) co_return std::unexpected(pxa::Error::cancelled);
            if (Clock::now()>deadline) co_return std::unexpected(pxa::Error::timed_out);
            if (auto yielded=co_await context->clock().yield(); !yielded) co_return yielded;
        }
        if (offset && recording_buffer_size) {
            if (auto flushed=co_await flush_recording(); !flushed) co_return flushed;
        }
        if (!read_cookie) ++read_cookie;
        auto frame=offset ? co_await client.file_frame(video_file,offset,size,read_cookie) : co_await client.frame(port);
        if (!frame) co_return std::unexpected(frame.error());
        auto decoded=co_await context->assets().decode_image(std::move(*frame),image_options());
        if (!decoded) co_return std::unexpected(decoded.error());
        image.emplace(std::move(*decoded)); dirty=true;
        co_return pxa::Result<void>{};
    }
    void count_preview() {
        ++measured_frames;
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - measured_at).count();
        if (elapsed < 5000) return;
        log("Camera preview: frames=" + std::to_string(measured_frames) + " elapsed_ms=" + std::to_string(elapsed) +
            " paint_us=" + std::to_string(paint_us) + " paint_calls=" + std::to_string(paint_calls));
        measured_at = Clock::now(); measured_frames = 0; paint_us = 0; paint_calls = 0;
    }
    pxa::Task<void> update_record_preview(uint64_t session) {
        const auto started = Clock::now();
        ports::Client client(*context);
        auto prepared = co_await client.preview(port, false);
        record_preview_pending = false;
        if (prepared && port.handle() == session && foreground && record && preview) {
            image.emplace(std::move(*prepared));
            dirty = true;
            preview_us += std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - started).count();
            count_preview();
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> capture_loop(ports::Client client) {
        auto grant = co_await context->permissions().acquire(PXA_PERIPHERALS_PERMISSION, "camera.jpeg");
        if (!grant) co_return std::unexpected(grant.error());
        permission = std::move(*grant);
        const auto deadline = Clock::now() + std::chrono::seconds(20);
        active_profile=selected;
        const auto mode = video_mode;
        const auto requested_profile = profiles[active_profile];
        while (foreground && (preview || photograph || record)) {
            auto opened = co_await client.open_port(camera_info, PXA_PERIPHERALS_MODE_STREAM, requested_profile.id, 0, permission);
            if (opened) { port = std::move(*opened); break; }
            if ((opened.error() != pxa::Error::busy && opened.error() != pxa::Error::would_block) || Clock::now() > deadline)
                co_return std::unexpected(opened.error());
            if (auto yielded = co_await context->clock().yield(); !yielded) co_return yielded;
        }
        if (!port || !foreground || album || restart) co_return pxa::Result<void>{};
        active_frame_limit = requested_profile.max_frame_bytes;
        const bool h264 = requested_profile.encoding == PXA_VISION_H264;
        fast_record_preview = h264 && client.version_minor() >= 10;
        const bool concurrent_photo = requested_profile.live_photo();
        next_record_preview = {};
        native_preview = true;
        measured_at = Clock::now(); measured_frames = 0; paint_us = 0; paint_calls = 0;
        while (foreground && (preview || photograph || record || video_file)) {
            if (!record && video_file) break;
            if (!preview && !photograph && !record) break;
            uint32_t saved_offset=0,saved_size=0;
            bool photo_shown=false;
            const bool recording_fast = record && fast_record_preview;
            if (record || (photograph && !saving_photo)) {
                const auto started=Clock::now();
                auto frame = co_await client.frame(port, recording_fast);
                if (!frame) co_return std::unexpected(frame.error());
                auto captured = co_await read_frame(std::move(*frame),h264,recording_fast);
                if (!captured) co_return std::unexpected(captured.error());
                capture_us+=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started).count();
                if (record) {
                    const auto previous_frames=video_file ? video.frames : 0;
                    const auto writing=Clock::now();
                    auto appended = co_await append_video(*captured,requested_profile);
                    if (!appended) co_return appended;
                    storage_us+=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-writing).count();
                    if (video.frames!=previous_frames) { saved_offset=recorded_frame_offset; saved_size=captured->size; }
                }
                if (photograph) {
                    photograph = false;
                    saving_photo=true;
                    status.set("正在保存照片");
                    if (concurrent_photo && native_preview) {
                        auto task=context->tasks().start(save_photo(std::move(bytes),captured->size));
                        if (!task) { saving_photo=false; co_return task; }
                    } else {
                        // Older camera hosts share capture DMA with flash programming.
                        port.reset(); restart=foreground && preview && !album;
                        if (auto saved=co_await save_photo(std::move(bytes),captured->size); !saved) co_return saved;
                        photo_shown=true;
                        if (restart) break;
                    }
                }
            }
            if (preview && foreground && !recording_fast) {
                const auto showing=Clock::now();
                if (!photo_shown) {
                    if (auto shown=co_await show_preview(client,h264 ? 0 : saved_offset,h264 ? 0 : saved_size); !shown) co_return shown;
                    if (!preview_ready && !restart && selected==active_profile && foreground && !album) {
                        preview_ready=true;
                        last_ready_profile[mode]=requested_profile.id;
                        status.set(recovering_profile ? "内存暂时不足，已恢复可用画质" : "");
                        recovering_profile=false;
                    }
                }
                preview_us+=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-showing).count();
                count_preview();
            }
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> run() {
        auto client = co_await ports::open(*context);
        pxa::Result<void> result;
        if (!client) result = std::unexpected(client.error());
        else result = co_await capture_loop(*client);
        fast_record_preview = false;
        preview_ready=false;
        port.reset(); permission.reset();
        (void)context->window().keep_screen_on(foreground);
        auto finalized = co_await finish_video();
        record = false; shutter_label.set(""); refresh();
        if (!finalized) {
            (void)video_file.close();
            (void)co_await context->fs().remove("video.tmp");
            running=restart=false;
            co_return finalized;
        }
        running=false;
        if (!result && !restart && !recording_write_error && foreground && !album && result.error()!=pxa::Error::denied &&
            profiles[active_profile].encoding==PXA_VISION_H264) {
            const auto& failed=profiles[active_profile];
            for (size_t i=0; i<profile_count; ++i) {
                if (profiles[i].encoding!=PXA_VISION_JPEG || profiles[i].width!=failed.width ||
                    profiles[i].height!=failed.height) continue;
                selected=video_profile=i;
                show_profile();
                status.set("H.264 暂不可用，已切换 MJPEG");
                log("Camera H264 fallback: "+std::to_string(int(result.error())));
                restart=true;
                break;
            }
        }
        if (!result && !restart && !recovering_profile && foreground && !album &&
            result.error()==pxa::Error::resource_limit) {
            if (const auto fallback=camera_profiles::recover(profile_span(),active_profile,last_ready_profile[video_mode])) {
                selected=*fallback;
                (video_mode ? video_profile : photo_profile)=selected;
                show_profile();
                log("Camera memory recovery to profile "+std::to_string(profiles[selected].id));
                recovering_profile=restart=true;
            }
        }
        if (!result && !restart && foreground && !album) co_return result;
        co_return pxa::Result<void>{};
    }
    void start() {
        if (delete_target || deleting) return;
        if (foreground && !album) preview=true;
        if (running) return;
        if (!profile_count || discovering) {
            preview = photograph = record = false;
            status.set("摄像头档位尚未就绪"); return;
        }
        running = true; preview_ready=false; status.set("正在打开摄像头");
        (void)context->window().keep_screen_on(true);
        if (auto task = context->tasks().start(run()); !task) fail(task.error());
    }
    void switch_preview() {
        recovering_profile=false;
        preview_ready=false;
        if (running || saving_photo) {
            restart=true; preview=false; photograph=false;
            status.set("正在切换画质");
        } else {
            image.reset(); dirty=true; paint();
            start();
        }
    }
    void take_photo() {
        if (delete_target || deleting) return;
        if (restart || (running && !preview_ready)) { status.set("正在切换画质，请稍候"); return; }
        photograph = true; start();
    }
    void toggle_record() {
        if (delete_target || deleting) return;
        if (!record && (restart || (running && !preview_ready))) { status.set("正在切换画质，请稍候"); return; }
        if (!record && saving_photo) { status.set("正在保存照片"); return; }
        if (!record && video_file) return;
        record = !record;
        if (record) { capture_us=storage_us=preview_us=0; recording_write_error.reset(); }
        shutter_label.set(record ? "停止" : ""); refresh();
        if (record) { preview = true; start(); }
    }
    void next_profile() {
        if (delete_target || deleting) return;
        if (!profile_count || discovering) return;
        if (record || video_file) { status.set("请先结束录像"); return; }
        if (profile_count == 1) { status.set("设备提供原生 JPEG 档位"); return; }
        const bool oriented = camera_profiles::orient(profile_span(), selected, portrait_capture).has_value();
        for (size_t step = 1; step <= profile_count; ++step) {
            const auto candidate = (selected + step) % profile_count;
            if (!video_mode && profiles[candidate].encoding != PXA_VISION_JPEG) continue;
            if (!oriented || camera_profiles::matches(profiles[candidate], portrait_capture)) { selected=candidate; break; }
        }
        (video_mode ? video_profile : photo_profile) = selected;
        show_profile();
        switch_preview();
    }
    void refresh_video_controls() {
        const int state=delete_target || deleting ? 2 : chrome.get() ? 1 : 0;
        if (video_output.controls_changed(state))
            (void)context->tasks().start(video_output.controls(state));
    }
    void refresh() {
        pointer.reset(); layout_revision.set(layout_revision.get() + 1); dirty = true;
        refresh_video_controls();
    }
    static uint32_t sequence(std::string_view name, bool video) {
        const std::string_view prefix = video ? "video-" : "photo-", suffix = video ? (name.ends_with(".mkv") ? ".mkv" : ".avi") : ".jpg";
        if (!name.starts_with(prefix) || !name.ends_with(suffix)) return 0;
        name = name.substr(prefix.size(), name.size()-prefix.size()-suffix.size());
        uint32_t value = 0;
        auto parsed = std::from_chars(name.data(), name.data()+name.size(), value);
        return parsed.ec == std::errc{} && parsed.ptr == name.data()+name.size() ? value : 0;
    }
    static bool valid_media_name(std::string_view name, bool video, uint32_t id) {
        return id && name.size()<=20 && name.find_first_of("/\\") == name.npos &&
            name.find('\0') == name.npos && sequence(name,video)==id;
    }
    bool delete_ready() const {
        return foreground && album && !gallery && !loading && !playing && !running &&
            !preview && !photograph && !record && !video_file && !discovering &&
            pending_back==BackTarget::none;
    }
    bool delete_matches(const DeleteTarget& target) const {
        return delete_ready() && media_epoch==target.epoch && album_video==target.video &&
            media_sequence==target.sequence && media_size==target.size && media_name==target.name &&
            valid_media_name(target.name,target.video,target.sequence);
    }
    void request_delete() {
        if (delete_target || deleting) return;
        if (!delete_ready()) { status.set("请先结束当前操作"); return; }
        if (!valid_media_name(media_name,album_video,media_sequence)) {
            status.set("请选择照片或视频"); return;
        }
        delete_target=DeleteTarget{media_name,media_sequence,media_size,album_video,media_epoch};
        delete_name.set(media_name); chrome.set(true); refresh();
    }
    void cancel_delete() {
        if (deleting || !delete_target) return;
        delete_target.reset(); refresh();
    }
    pxa::Task<void> remove_selected(DeleteTarget target) {
        auto cancelled=[this] {
            deleting=false; status.set("文件已变化，请重新选择"); refresh();
        };
        if (!deleting || !delete_matches(target)) { cancelled(); co_return pxa::Result<void>{}; }
        const auto path="album/"+target.name;
        auto info=co_await context->fs().stat(path);
        // Selection and activity can change while an FS response is pending.
        if (!deleting || !delete_matches(target)) { cancelled(); co_return pxa::Result<void>{}; }
        if (!info) {
            deleting=false;
            status.set(info.error()==pxa::Error::not_found ? "文件已变化，请重新选择" : "暂时无法删除，请重试");
            refresh(); co_return pxa::Result<void>{};
        }
        if (info->kind!=pxa::FileKind::regular || info->size!=target.size) {
            deleting=false; status.set("文件已变化，请重新选择"); refresh();
            co_return pxa::Result<void>{};
        }
        // Paused playback still owns its file. No read/decode task is active
        // here: both loading and playing were checked before and after stat.
        if (auto closed=playback_file.close(); !closed) {
            deleting=false; status.set("暂时无法删除，请重试"); refresh();
            co_return pxa::Result<void>{};
        }
        speaker.reset(); playback_permission.reset();
        if (playback_decoder) { opus_decoder_destroy(playback_decoder); playback_decoder=nullptr; }
        image.reset(); album_thumbnail.reset();
        for (auto& item:items) item.thumbnail.reset();
        dirty=true; paint();
        auto removed=co_await context->fs().remove(path);
        if (!removed) {
            log("Camera delete failed: "+path+" error="+std::to_string(int(removed.error())));
            const bool restore=delete_matches(target);
            deleting=false;
            if (restore) {
                loading=true; loading_epoch=target.epoch;
                auto loaded=co_await scan_album(target.sequence,target.epoch,target.name);
                if (!loaded) log("Camera restore after delete: "+std::to_string(int(loaded.error())));
            }
            status.set("删除失败，请重试"); refresh();
            co_return pxa::Result<void>{};
        }
        log("Camera deleted: "+path);
        media_name.clear(); media_sequence=0; media_size=0;
        movie={}; playback_index=0; playback_offset=224;
        deleting=false; gallery=true; gallery_reload=false;
        grid_page=0; grid_anchor=0; grid_newer=false; ++media_epoch;
        refresh();
        if (foreground) load_grid(0,false);
        else gallery_reload=true;
        co_return pxa::Result<void>{};
    }
    void confirm_delete() {
        if (deleting || !delete_target) return;
        auto target=*delete_target;
        if (!delete_matches(target)) {
            delete_target.reset(); status.set("文件已变化，请重新选择"); refresh(); return;
        }
        delete_target.reset(); deleting=true; status.set("正在删除"); refresh();
        if (auto task=context->tasks().start(remove_selected(std::move(target))); !task) {
            deleting=false; status.set("暂时无法删除，请重试"); refresh();
        }
    }
    pxa::Task<void> read_exact(pxa::File& file, uint64_t offset, size_t size) {
        size_t received = 0;
        const auto deadline = Clock::now() + std::chrono::seconds(15);
        while (received < size) {
            if (!read_cookie) ++read_cookie;
            auto result = file.read_at(offset+received, read_cookie, std::span(read_packet).first(24+size-received));
            if (result) {
                if (!*result) co_return std::unexpected(pxa::Error::protocol_error);
                // Preserve partial results before preparing the next ReadAt header.
                std::memcpy(read_body.data()+received, read_packet.data()+24, *result);
                received += *result; ++read_cookie;
            } else if (result.error() != pxa::Error::would_block) {
                (void)file.cancel_read_at(read_cookie);
                log("Camera file read: offset="+std::to_string(offset+received)+" bytes="+std::to_string(size-received)+" error="+std::to_string(int(result.error())));
                co_return std::unexpected(result.error());
            }
            if (!result) {
                if (auto tick=co_await context->clock().yield(); !tick) {
                    (void)file.cancel_read_at(read_cookie); co_return tick;
                }
            }
            if (Clock::now() > deadline) {
                (void)file.cancel_read_at(read_cookie);
                co_return std::unexpected(pxa::Error::timed_out);
            }
            if (!result) { if (auto yielded = co_await context->clock().yield(); !yielded) co_return yielded; }
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> read_playback(uint64_t offset, std::span<std::byte> target) {
        const auto deadline=Clock::now()+std::chrono::seconds(10);
        while (!target.empty()) {
            if (offset>=playback_cache_offset && offset-playback_cache_offset<playback_cache_bytes) {
                const auto position=size_t(offset-playback_cache_offset);
                const auto count=std::min(target.size(),playback_cache_bytes-position);
                std::copy_n(playback_cache.get()+position,count,target.begin());
                target=target.subspan(count); offset+=count;
                continue;
            }
            if (playback_file_position!=offset) {
                auto position=co_await playback_file.seek(int64_t(offset));
                if (!position || *position!=offset)
                    co_return std::unexpected(position ? pxa::Error::io_error : position.error());
                playback_file_position=offset;
            }
            const bool cache=playback_cache && target.size()<playback_cache_capacity;
            auto read_into=cache ? std::span(playback_cache.get(),playback_cache_capacity) :
                target.first(std::min(target.size(),playback_cache_capacity));
            auto count=playback_file.read(read_into);
            if (count && *count) {
                playback_file_position+=*count;
                if (cache) { playback_cache_offset=offset; playback_cache_bytes=*count; }
                else { target=target.subspan(*count); offset+=*count; }
            } else if (!count && count.error()==pxa::Error::would_block && Clock::now()<deadline) {
                if (auto tick=co_await context->clock().yield(); !tick) co_return tick;
            } else co_return std::unexpected(count ? pxa::Error::io_error : count.error());
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> play_pcm_chunk(uint32_t offset, uint32_t size) {
        if (size&1) co_return std::unexpected(pxa::Error::protocol_error);
        while (size) {
            const auto count=std::min(size,uint32_t(640));
            if (auto read=co_await read_playback(offset,std::span(read_body).first(count)); !read) co_return read;
            size_t accepted=0;
            const auto deadline=Clock::now()+std::chrono::seconds(5);
            while (speaker && accepted<count) {
                auto written=speaker->write_pcm(std::span(read_body).subspan(accepted,count-accepted));
                if (written) accepted+=*written;
                else if (written.error()!=pxa::Error::would_block) co_return std::unexpected(written.error());
                if (Clock::now()>deadline) co_return std::unexpected(pxa::Error::timed_out);
                if (accepted<count) { if (auto yielded=co_await context->clock().yield(); !yielded) co_return yielded; }
            }
            offset+=count; size-=count;
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<void> play_opus_chunk(uint32_t offset,uint32_t size) {
        if (size>microphone_packet.size() || !playback_decoder) co_return std::unexpected(pxa::Error::protocol_error);
        if (auto read=co_await read_playback(offset,std::span(read_body).first(size)); !read) co_return read;
        const auto samples=opus_decode(playback_decoder,reinterpret_cast<const unsigned char*>(read_body.data()),size,
            microphone_pcm.data(),microphone_pcm.size(),0);
        if (samples<=0) co_return std::unexpected(pxa::Error::protocol_error);
        auto pcm=std::as_bytes(std::span(microphone_pcm).first(size_t(samples)));
        size_t position=0;
        while (speaker && position<pcm.size()) {
            const auto count=std::min(pcm.size()-position,size_t(640));
            auto written=speaker->write_pcm(pcm.subspan(position,count));
            if (written) position+=*written;
            else if (written.error()!=pxa::Error::would_block) {
                log("Camera Opus playback submit: samples="+std::to_string(samples)+" bytes="+std::to_string(count)+" error="+std::to_string(int(written.error())));
                co_return std::unexpected(written.error());
            }
            if (position<pcm.size()) { if (auto yielded=co_await context->clock().yield(); !yielded) co_return yielded; }
        }
        co_return pxa::Result<void>{};
    }
    bool current_media(uint32_t epoch) const {
        return foreground && album && !gallery && epoch==media_epoch;
    }
    pxa::Task<void> decode_video_frame(ports::Client& client, uint32_t epoch) {
        while (playback_offset<movie.end) {
            const auto header_size=movie.matroska ? camera_media::mkv_block_header_bytes : 8u;
            if (auto read=co_await read_playback(playback_offset,std::span(read_body).first(header_size)); !read) co_return read;
            if (!current_media(epoch)) co_return pxa::Result<void>{};
            const auto block=movie.matroska ? camera_media::mkv_block(std::span(read_body).first(header_size),playback_offset,movie.end) : camera_media::MkvBlock{};
            const auto length=movie.matroska ? block.size : camera_media::chunk_bytes(std::span(read_body).first(8),playback_offset,movie.end);
            if (!length) co_return std::unexpected(pxa::Error::protocol_error);
            const bool is_video=movie.matroska ? block.track==1 : !std::memcmp(read_body.data(),"00dc",4);
            const bool is_audio=movie.matroska ? block.track==2 : !std::memcmp(read_body.data(),"01wb",4);
            const auto offset=playback_offset+header_size;
            playback_offset+=movie.matroska ? header_size+length : 8+length+(length&1);
            if (is_audio && movie.audio) {
                if (speaker) {
                    auto played=movie.matroska ? co_await play_opus_chunk(offset,length) : co_await play_pcm_chunk(offset,length);
                    if (!played) co_return played;
                }
            } else if (is_video) {
                if (video_output.active()) {
                    auto packet=video_output.receive(length);
                    if (packet.empty()) co_return std::unexpected(pxa::Error::limit_exceeded);
                    if (auto read=co_await read_playback(offset,packet); !read) co_return read;
                    if (!current_media(epoch)) co_return pxa::Result<void>{};
                    if (movie.h264 && !camera_media::annex_sample(packet))
                        co_return std::unexpected(pxa::Error::protocol_error);
                    const auto pts=movie.matroska ? block.ms*1000 : uint64_t(playback_index)*movie.period_us;
                    auto decoded=co_await video_output.decode(*context,pts);
                    if (!current_media(epoch)) co_return pxa::Result<void>{};
                    if (!decoded) co_return std::unexpected(decoded.error());
                    playback_timestamp_ms=pts/1000;
                    if (*decoded) {
                        const auto due=playback_due+std::chrono::microseconds(pts);
                        while (current_media(epoch) && playing && Clock::now()<due) {
                            if (auto tick=co_await context->clock().yield(); !tick) co_return tick;
                        }
                        if (!current_media(epoch)) co_return pxa::Result<void>{};
                        auto presented=video_output.show();
                        if (!presented && presented.error()!=pxa::Error::would_block && presented.error()!=pxa::Error::busy)
                            co_return presented;
                    }
                    ++playback_index;
                    co_return pxa::Result<void>{};
                }
                if (length>viewing_jpeg_limit) co_return std::unexpected(pxa::Error::limit_exceeded);
                if (movie.matroska && playing) {
                    playback_timestamp_ms=block.ms;
                    while (foreground && playing && Clock::now()<playback_due+std::chrono::milliseconds(block.ms)) {
                        if (auto yielded=co_await context->clock().yield(); !yielded) co_return yielded;
                    }
                }
                auto frame=co_await client.file_frame(playback_file,offset,length,read_cookie);
                if (!current_media(epoch)) co_return pxa::Result<void>{};
                if (!frame) {
                    log("Camera playback JPEG stream: offset="+std::to_string(offset)+" bytes="+std::to_string(length)+" error="+std::to_string(int(frame.error())));
                    co_return std::unexpected(frame.error());
                }
                auto decoded=co_await context->assets().decode_image(std::move(*frame),image_options());
                if (!current_media(epoch)) co_return pxa::Result<void>{};
                if (!decoded) co_return std::unexpected(decoded.error());
                image.emplace(std::move(*decoded)); dirty=true; ++playback_index;
                co_return pxa::Result<void>{};
            } else co_return std::unexpected(pxa::Error::protocol_error);
        }
        co_return pxa::Result<void>{};
    }
    pxa::Task<camera_media::MovieInfo> read_movie(pxa::File& file,uint64_t size) {
        if (size<224) co_return std::unexpected(pxa::Error::protocol_error);
        if (auto read=co_await read_exact(file,0,uint32_t(std::min<uint64_t>(512,size))); !read) co_return std::unexpected(read.error());
        auto info=camera_media::movie_info(read_body,size);
        if (!info.end && camera_media::get_be(read_body.data(),4)==0x1a45dfa3 && size>=576) {
            if (auto read=co_await read_exact(file,size-64,64); !read) co_return std::unexpected(read.error());
            info=camera_media::mkv_footer_info(std::span(read_body).first(64),size);
        }
        if (!info.end) co_return std::unexpected(pxa::Error::protocol_error);
        co_return info;
    }
    pxa::Task<void> open_video_output(const camera_media::MovieInfo& info, bool hardware_only=false) {
        const auto display=environment.display().get();
        const auto safe=safe_rectangle(display);
        const auto physical=[&](int dp) { return int(uint64_t(dp)*display.density_q16/65536); };
        const auto top=uint16_t(std::clamp(safe.y+physical(34),0,int(display.height)));
        const auto bottom=uint16_t(std::clamp(safe.y+safe.height-physical(62),int(top),int(display.height)));
        co_return co_await video_output.open(*context,info,uint16_t(display.width),uint16_t(display.height),
                                              top,bottom,hardware_only);
    }
    pxa::Task<bool> show_photo_native(uint32_t epoch) {
        const auto header=std::min<uint64_t>(read_body.size(),media_size);
        if (!header || media_size>viewing_jpeg_limit) co_return false;
        auto prefix=std::span(read_body).first(header);
        if (auto read=co_await read_playback(0,prefix); !read || !current_media(epoch)) co_return false;
        const auto dimensions=camera_media::jpeg_size(prefix);
        if (!dimensions.width || !dimensions.height) co_return false;
        camera_media::MovieInfo still{};
        still.size=dimensions;
        auto output=co_await open_video_output(still,true);
        if (!output || !current_media(epoch)) co_return false;
        auto packet=video_output.receive(uint32_t(media_size));
        if (packet.empty()) co_return false;
        if (auto read=co_await read_playback(0,packet); !read || !current_media(epoch)) co_return false;
        auto decoded=co_await video_output.decode(*context,0);
        if (!decoded || !*decoded || !current_media(epoch)) co_return false;
        co_return bool(video_output.show());
    }
    pxa::Task<pxa::Asset> decode_album_photo(const std::string& path, uint32_t epoch) {
        auto options=image_options();
        options.max_width=options.max_height=512;
        options.max_pixels=512*512;
        // Assets checks the requested encoded limit before reading any bytes.
        // The camera capture ceiling can be larger than the file decoder's.
        options.max_encoded_bytes=uint32_t(media_size);
        for (unsigned attempt=0; ; ++attempt) {
            auto file=co_await context->fs().open(path,pxa::OpenMode::read);
            if (!file) co_return std::unexpected(file.error());
            if (!current_media(epoch)) co_return std::unexpected(pxa::Error::cancelled);
            auto decoded=co_await context->assets().decode_image(std::move(*file),options);
            if (decoded || attempt || !current_media(epoch) ||
                (decoded.error()!=pxa::Error::resource_limit && decoded.error()!=pxa::Error::busy &&
                 decoded.error()!=pxa::Error::would_block))
                co_return decoded;
            options.max_width=options.max_height=160;
            options.max_pixels=160*160;
            if (auto yielded=co_await context->clock().yield(); !yielded)
                co_return std::unexpected(yielded.error());
            if (!current_media(epoch)) co_return std::unexpected(pxa::Error::cancelled);
        }
    }
    pxa::Task<void> scan_album(uint32_t requested, uint32_t epoch, std::string requested_name={}) {
        AlbumLoad guard{*this,epoch};
        while ((running || saving_photo || thumbnail_loading) && foreground && album && epoch == media_epoch) {
            if (auto yielded = co_await context->clock().yield(); !yielded) co_return yielded;
        }
        if (!foreground || !album || gallery || epoch != media_epoch) co_return pxa::Result<void>{};
        image.reset(); dirty = true;
        auto directory = co_await context->fs().directory("album");
        if (!directory) co_return std::unexpected(directory.error());
        media_total = older_media = newer_media = 0;
        uint32_t chosen = requested;
        std::string newest_name;
        uint64_t newest_size = 0;
        for (;;) {
            auto entry = co_await directory->next();
            if (!entry) co_return std::unexpected(entry.error());
            if (!*entry) break;
            const auto id = sequence((**entry).name(), album_video);
            if (!id || (**entry).info.kind != pxa::FileKind::regular) continue;
            ++media_total;
            if (!requested && id > chosen) {
                chosen = id; newest_name = (**entry).bytes; newest_size = (**entry).info.size;
            }
            if (requested == id && (requested_name.empty() || requested_name==(**entry).name())) { newest_name = (**entry).bytes; newest_size = (**entry).info.size; }
            if (requested && id < requested) older_media = std::max(older_media, id);
            if (requested && id > requested && (!newer_media || id < newer_media)) newer_media = id;
        }
        if (!foreground || !album || gallery || epoch != media_epoch) co_return pxa::Result<void>{};
        (void)directory->close();
        if (!requested && chosen) co_return co_await scan_album(chosen, epoch, std::move(newest_name));
        media_sequence = chosen; media_name = std::move(newest_name); media_size = newest_size;
        album_title.set(album_video ? "视频" : "照片");
        if (media_name.empty()) {
            status.set(album_video ? "还没有视频" : "还没有照片"); loading = false;
            co_return pxa::Result<void>{};
        }
        status.set((album_video ? "视频 " : "照片 ") + std::to_string(media_sequence) + " · 共 " + std::to_string(media_total) + (album_video ? " 段" : " 张"));
        if (!album_video && media_size>viewing_jpeg_limit) {
            status.set("文件较大，暂时无法查看"); loading=false; refresh();
            co_return pxa::Result<void>{};
        }
        const auto path="album/"+media_name;
        if (!album_video) {
            auto decoded=co_await decode_album_photo(path,epoch);
            if (!current_media(epoch)) co_return pxa::Result<void>{};
            if (decoded) {
                log("Camera photo opened: "+media_name+" bytes="+std::to_string(media_size));
                image.emplace(std::move(*decoded));
                refresh();
                co_return pxa::Result<void>{};
            }
            if (decoded.error()!=pxa::Error::unsupported && decoded.error()!=pxa::Error::limit_exceeded)
                co_return std::unexpected(decoded.error());
        }
        auto opened = co_await context->fs().open(path, pxa::OpenMode::read);
        if (!current_media(epoch)) co_return pxa::Result<void>{};
        if (!opened) co_return std::unexpected(opened.error());
        playback_file = std::move(*opened); playback_file_position=UINT64_MAX;
        playback_cache_bytes=0;
        if (album_video) {
            if (!playback_cache) playback_cache.reset(new(std::nothrow) std::byte[playback_cache_capacity]);
            auto parsed=co_await read_movie(playback_file,media_size);
            if (!current_media(epoch)) { (void)playback_file.close(); co_return pxa::Result<void>{}; }
            if (!parsed) co_return std::unexpected(parsed.error());
            movie=*parsed;
            auto output=co_await open_video_output(movie);
            if (!current_media(epoch)) { video_output.reset(); (void)playback_file.close(); co_return pxa::Result<void>{}; }
            if (!output && movie.h264) co_return output;
            playback_offset = movie.data; playback_index = 0;
            auto client = co_await ports::open(*context);
            if (!current_media(epoch)) { (void)playback_file.close(); co_return pxa::Result<void>{}; }
            if (!client) co_return std::unexpected(client.error());
            auto decoded=co_await decode_video_frame(*client,epoch);
            if (!current_media(epoch)) { (void)playback_file.close(); co_return pxa::Result<void>{}; }
            if (!decoded) co_return decoded;
        } else {
            auto native=co_await show_photo_native(epoch);
            if (!current_media(epoch)) { video_output.reset(); (void)playback_file.close(); co_return pxa::Result<void>{}; }
            (void)playback_file.close();
            if (!native || !*native) {
                video_output.reset();
                co_return std::unexpected(native ? pxa::Error::limit_exceeded : native.error());
            }
        }
        loading = false; refresh();
        co_return pxa::Result<void>{};
    }
    void load_album(uint32_t requested = 0, std::string requested_name={}) {
        if (delete_target || deleting || loading || playing) return;
        loading = true; playback_file.close(); video_output.reset();
        if (playback_decoder) { opus_decoder_destroy(playback_decoder); playback_decoder=nullptr; }
        shutter_label.set(album_video ? "播放" : "");
        status.set("正在读取相册");
        loading_epoch=++media_epoch;
        if (auto task = context->tasks().start(scan_album(requested, loading_epoch, std::move(requested_name))); !task) fail(task.error());
    }
    void open_album() {
        if (delete_target || deleting) return;
        if (loading) return;
        preview=photograph=record=restart=false;
        album=gallery=true; album_video=false; grid_page=0; chrome.set(true);
        shutter_label.set(""); refresh(); load_grid(0,false);
    }
    void close_album() {
        if (delete_target || deleting) return;
        if (loading || playing || thumbnail_loading) {
            pending_back=BackTarget::camera; playing=false; speaker.reset(); ++media_epoch; return;
        }
        ++media_epoch; gallery_reload=false; playback_file.close(); video_output.reset(); image.reset(); album=gallery=false;
        playback_cache.reset();
        if (playback_decoder) { opus_decoder_destroy(playback_decoder); playback_decoder=nullptr; }
        for (auto& item:items) item.thumbnail.reset();
        chrome.set(true); shutter_label.set(""); refresh(); preview=true; start();
    }
    void return_to_grid() {
        if (delete_target || deleting) return;
        if (loading || playing) {
            pending_back=BackTarget::gallery; playing=false; speaker.reset(); ++media_epoch; return;
        }
        playback_file.close(); video_output.reset(); image.reset();
        if (playback_decoder) { opus_decoder_destroy(playback_decoder); playback_decoder=nullptr; }
        gallery=true; chrome.set(true);
        refresh(); load_grid(grid_anchor,grid_newer);
    }
    void select_mode(bool video) {
        if (delete_target || deleting) return;
        if (loading || playing || record || video_file) return;
        if (album) {
            album_video=video; grid_page=0; load_grid(0,false);
        } else if (video_mode != video) {
            (video_mode ? video_profile : photo_profile) = selected;
            video_mode = video;
            selected = video_mode ? video_profile : photo_profile;
            if (profile_count) show_profile();
            if (profile_count) switch_preview();
        }
        refresh();
    }
    pxa::Task<void> play_video(uint32_t epoch) {
        auto client = co_await ports::open(*context);
        if (!client) co_return std::unexpected(client.error());
        if (playback_offset >= movie.end || playback_index<=1) {
            playback_offset = movie.data; playback_index = 0; playback_timestamp_ms=0;
            video_output.rewind();
        }
        if (movie.audio) {
            auto grant=co_await context->permissions().acquire("audio.playback","media");
            if (grant) {
                playback_permission=std::move(*grant);
                auto opened=co_await context->audio().open_pcm(playback_permission,16000,1);
                if (opened) {
                    speaker.emplace(std::move(*opened));
                    if (auto configured=co_await speaker->graph(0); !configured) co_return configured;
                    if (movie.matroska && !playback_decoder) {
                        int error=0;playback_decoder=opus_decoder_create(16000,1,&error);
                        if (!playback_decoder) speaker.reset();
                    }
                }
            }
        }
        playback_due = Clock::now()-std::chrono::milliseconds(movie.matroska ? playback_timestamp_ms : 0);
        while (foreground && album && !gallery && playing && epoch == media_epoch && playback_offset < movie.end) {
            if (auto decoded = co_await decode_video_frame(*client,epoch); !decoded) co_return decoded;
            if (!movie.matroska && !video_output.active()) playback_due += std::chrono::microseconds(movie.period_us);
            while (!movie.matroska && !video_output.active() && !speaker && foreground && playing && Clock::now() < playback_due) {
                if (auto yielded = co_await context->clock().yield(); !yielded) co_return yielded;
            }
        }
        if (speaker && playback_offset>=movie.end) {
            const auto deadline=Clock::now()+std::chrono::seconds(1);
            while (foreground && playing && Clock::now()<deadline) {
                auto state=co_await speaker->query();
                if (!state || !state->queued_samples) break;
                if (auto yielded=co_await context->clock().yield(); !yielded) co_return yielded;
            }
        }
        speaker.reset();
        if (!current_media(epoch)) { video_output.reset(); (void)playback_file.close(); }
        if (playback_decoder && (!current_media(epoch) || playback_offset>=movie.end)) { opus_decoder_destroy(playback_decoder); playback_decoder=nullptr; }
        playing = false; loading = false; shutter_label.set("播放");
        (void)context->window().keep_screen_on(foreground); refresh();
        log("Camera video playback: frames=" + std::to_string(playback_index));
        co_return pxa::Result<void>{};
    }
    void shutter() {
        if (delete_target || deleting) return;
        if (!album) { if (video_mode) toggle_record(); else take_photo(); return; }
        if (!album_video || !playback_file || (loading && !playing)) return;
        if (playing) { playing = false; speaker.reset(); shutter_label.set("播放"); return; }
        playing = loading = true; shutter_label.set("暂停");
        (void)context->window().keep_screen_on(true);
        if (auto task = context->tasks().start(play_video(media_epoch)); !task) fail(task.error());
    }
    pxa::Task<pxa::Asset> make_thumbnail(std::string path, uint64_t size, bool video, uint32_t* duration=nullptr) {
        if (!video && (!size || size>viewing_jpeg_limit)) co_return std::unexpected(pxa::Error::limit_exceeded);
        auto file=co_await context->fs().open(path,pxa::OpenMode::read);
        if (!file) co_return std::unexpected(file.error());
        pxa::ImageDecodeOptions options{.max_width=64,.max_height=64,.max_pixels=4096,
            .max_encoded_bytes=video ? viewing_jpeg_limit : uint32_t(size),.formats=pxa::ImageFormats::jpeg};
        if (!video) co_return co_await context->assets().decode_image(std::move(*file),options);
        auto parsed=co_await read_movie(*file,size);
        if (!parsed) co_return std::unexpected(parsed.error());
        const auto header=*parsed;
        if (duration) *duration=uint32_t(std::min<uint64_t>(UINT32_MAX,
            (uint64_t(header.frames)*header.period_us+999999)/1000000));
        if (header.h264) co_return std::unexpected(pxa::Error::unsupported);
        const auto chunk_header=header.matroska ? camera_media::mkv_block_header_bytes : 8u;
        if (auto read=co_await read_exact(*file,header.data,chunk_header); !read) co_return std::unexpected(read.error());
        const auto length=header.matroska ? camera_media::mkv_block(std::span(read_body).first(chunk_header),header.data,header.end).size : camera_media::frame_bytes(std::span(read_body).first(8),header.data,header.end);
        if (!length || length>viewing_jpeg_limit) co_return std::unexpected(pxa::Error::limit_exceeded);
        options.max_encoded_bytes=length;
        auto client=co_await ports::open(*context);
        if (!client) co_return std::unexpected(client.error());
        auto frame=co_await client->file_frame(*file,header.data+chunk_header,length,read_cookie);
        if (!frame) co_return std::unexpected(frame.error());
        co_return co_await context->assets().decode_image(std::move(*frame),options);
    }
    pxa::Task<void> scan_grid(uint32_t anchor, bool newer, uint32_t epoch, size_t limit) {
        AlbumLoad guard{*this,epoch};
        while ((running || saving_photo || thumbnail_loading) && foreground && album && epoch==media_epoch) {
            if (auto yielded=co_await context->clock().yield(); !yielded) co_return yielded;
        }
        if (!foreground || !gallery || epoch!=media_epoch) co_return pxa::Result<void>{};
        image.reset();
        for (auto& item:items) item=AlbumItem{};
        item_count=0; media_total=0; dirty=true;
        auto directory=co_await context->fs().directory("album");
        if (!directory) co_return std::unexpected(directory.error());
        uint32_t oldest=UINT32_MAX,newest=0;
        for (;;) {
            auto entry=co_await directory->next();
            if (!entry) co_return std::unexpected(entry.error());
            if (!*entry) break;
            const auto id=sequence((**entry).name(),album_video);
            if (!id || (**entry).info.kind!=pxa::FileKind::regular) continue;
            ++media_total; oldest=std::min(oldest,id); newest=std::max(newest,id);
            if (anchor && (newer ? id<=anchor : id>=anchor)) continue;
            size_t at=0;
            while (at<item_count && (newer ? items[at].sequence<id : items[at].sequence>id)) ++at;
            if (at>=limit) continue;
            item_count=std::min(limit,item_count+1);
            for (size_t i=item_count-1;i>at;--i) items[i]=std::move(items[i-1]);
            items[at]=AlbumItem{(**entry).bytes,id,0,(**entry).info.size,{}};
        }
        if (!foreground || !gallery || epoch!=media_epoch) co_return pxa::Result<void>{};
        (void)directory->close();
        if (newer) std::reverse(items.begin(),items.begin()+item_count);
        grid_has_newer=item_count && items[0].sequence<newest;
        grid_has_older=item_count && items[item_count-1].sequence>oldest;
        page_label.set(std::to_string(grid_page+1)+" / "+std::to_string(std::max<size_t>(1,(media_total+limit-1)/limit))+
            " · "+std::to_string(media_total)+(album_video ? " 段" : " 张"));
        status.set(std::to_string(media_total)+(album_video ? " 段视频" : " 张照片")); refresh();
        loading=false;
        struct Thumbnails { bool& busy; ~Thumbnails() { busy=false; } } thumbnail_guard{thumbnail_loading};
        thumbnail_loading=true;
        for (size_t i=0;i<item_count;++i) {
            uint32_t duration=0;
            auto thumbnail=co_await make_thumbnail("album/"+items[i].name,items[i].size,album_video,&duration);
            if (!foreground || !gallery || epoch!=media_epoch) co_return pxa::Result<void>{};
            items[i].duration=duration;
            if (thumbnail) items[i].thumbnail.emplace(std::move(*thumbnail));
            dirty=true;
        }
        co_return pxa::Result<void>{};
    }
    void load_grid(uint32_t anchor, bool newer) {
        if (delete_target || deleting) return;
        if (loading || playing) return;
        loading=true; grid_anchor=anchor; grid_newer=newer; page_size=size_t(grid_columns*grid_rows);
        status.set("正在读取相册"); page_label.set("正在读取");
        loading_epoch=++media_epoch;
        if (auto task=context->tasks().start(scan_grid(anchor,newer,loading_epoch,page_size)); !task) fail(task.error());
    }
    void grid_previous() {
        if (delete_target || deleting) return;
        if (!loading && grid_has_newer && item_count) {
            if (grid_page) --grid_page;
            load_grid(items[0].sequence,true);
        }
    }
    void grid_next() {
        if (delete_target || deleting) return;
        if (!loading && grid_has_older && item_count) {
            ++grid_page; load_grid(items[item_count-1].sequence,false);
        }
    }
    void open_item(size_t index) {
        if (delete_target || deleting) return;
        if (loading || index>=item_count) return;
        const auto selected_id=items[index].sequence;
        const auto selected_name=items[index].name;
        for (auto& item:items) item.thumbnail.reset();
        gallery=false; chrome.set(true); refresh(); load_album(selected_id,selected_name);
    }
    void pointer_event(const CanvasPointer& event) {
        if (delete_target || deleting) return;
        if (!album || gallery) return;
        if (event.action()==PointerPhase::down) {
            if (pointer.active() && !pointer.owns(event)) pointer.reset();
            if (pointer.try_capture(event)) { pointer_x=event.x; pointer_y=event.y; }
            return;
        }
        if (!pointer.owns(event) || !event.ended()) return;
        const auto dx=event.x-pointer_x,dy=event.y-pointer_y;
        const bool up=event.action()==PointerPhase::up;
        (void)pointer.release(event);
        if (!up) return;
        if (!loading && !playing && std::abs(dx)>30 && std::abs(dx)>std::abs(dy)*2) {
            const auto target=dx<0 ? older_media : newer_media;
            if (target) load_album(target);
        } else if (std::abs(dx)<12 && std::abs(dy)<12) {
            chrome.set(!chrome.get()); dirty=true; refresh_video_controls();
        }
    }
    void paint() {
        if (!dirty || !canvas.mounted()) return;
        const auto started = Clock::now();
        commands.reset();
        if (!video_output.active()) commands.rect(0,0,width,height,0x080a0dff);
        if (album && gallery) {
            for (size_t i=0;i<item_count;++i) {
                const int x=grid_x+int(i%grid_columns)*(tile_width+4);
                const int y=grid_y+int(i/grid_columns)*(tile_height+4);
                commands.rect(x,y,tile_width,tile_height,0x20242bff);
                if (items[i].thumbnail) commands.image({x,y,tile_width,tile_height},*items[i].thumbnail,ImageFit::cover);
                if (album_video) {
                    char label[24];
                    std::snprintf(label,sizeof(label),"%u:%02u",items[i].duration/60,items[i].duration%60);
                    commands.rect(x,y+tile_height-14,tile_width,14,0x000000a0);
                    commands.text(x+2,y+tile_height-13,uint32_t(std::max(1,tile_width-4)),0xffffffff,label,2,2);
                }
            }
        } else {
            if (image) {
                const auto pixels=image->descriptor();
                const auto sampling=album ? ImageSampling::smooth : ImageSampling::nearest;
                const bool panel_preview=(pixels.width==840 && pixels.height==472) || (pixels.width==472 && pixels.height==840);
                const int native_width=camera_geometry::native_preview_extent(pixels.width,density_q16);
                const int native_height=camera_geometry::native_preview_extent(pixels.height,density_q16);
                if (!album && ((panel_preview && native_width<=width && native_height<=height) ||
                    (profile_count && ((profiles[selected].width==320 && profiles[selected].height==240) ||
                    (profiles[selected].width==240 && profiles[selected].height==320))))) {
                    commands.image({(width-native_width)/2,(height-native_height)/2,native_width,native_height},*image,ImageFit::contain,255,sampling);
                } else commands.image({0,0,width,height},*image,ImageFit::contain,255,sampling);
            }
            if (!album && album_thumbnail) {
                const int left_width=(safe_width-12-58-20)/2;
                const int x=safe_x+6+(left_width-40)/2;
                const int y=safe_y+safe_height-6-16-3-58+9;
                commands.image({x,y,40,40},*album_thumbnail,ImageFit::cover);
            }
        }
        if (auto shown=canvas.present(commands); !shown) {
            log("Camera display error: "+std::to_string(int(shown.error()))); return;
        }
        dirty=false;
        paint_us += std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started).count();
        ++paint_calls;
    }
    pxa::Result<void> on_start(pxa::Context& ctx, std::span<const std::byte> config) {
        context = &ctx;
        ctx.tasks().on_error(this, [](void* self, pxa::Error error) noexcept { static_cast<CameraApp*>(self)->fail(error); });
        auto initialized = environment.initialize(config);
        if (initialized) {
            const auto display = environment.display().get();
            if (display.width != display.height) window_portrait = display.height > display.width;
            if (window_portrait) orient_profiles(*window_portrait);
            layout_revision.set(layout_revision.get() + 1);
        }
        if (!initialized) return initialized;
        return ctx.tasks().start(read_window());
    }
    void on_foreground(pxa::Context& ctx) {
        foreground = true; dirty = true;
        (void)ctx.window().keep_screen_on(true);
        (void)ctx.window().fullscreen(pxa::WindowBarMode::hidden, pxa::WindowBarMode::hidden);
        if (album) gallery_reload=true;
        if (!album && !running && !discovering) {
            discovering = true;
            if (auto task = ctx.tasks().start(discover()); !task) fail(task.error());
        }
    }
    pxa::Result<bool> on_event(pxa::Context&, const pxa::Event& event) {
        auto updated = environment.update(event);
        if (updated && *updated) { refresh(); if (album && gallery) gallery_reload=true; }
        if (window_portrait && *window_portrait != portrait_capture && !record && !video_file && !photograph)
            orient_profiles(*window_portrait);
        if (foreground && pending_back!=BackTarget::none && !loading && !thumbnail_loading && !deleting && !delete_target) {
            const auto target=pending_back; pending_back=BackTarget::none;
            if (target==BackTarget::camera) close_album(); else return_to_grid();
        }
        if (foreground && album && gallery_reload && !loading && !deleting && !delete_target) {
            gallery_reload=false;
            if (gallery) load_grid(grid_anchor,grid_newer); else load_album(media_sequence);
        }
        if (foreground && !album && restart && !running) {
            if (saving_photo) { paint(); return updated; }
            restart = false; preview = true;
            image.reset(); dirty = true;
            paint();
            start();
        }
        if (foreground && record && preview && port && fast_record_preview && !record_preview_pending) {
            const auto now = Clock::now();
            if (now >= next_record_preview) {
                next_record_preview = now + std::chrono::milliseconds(66);
                record_preview_pending = true;
                if (!context->tasks().start(update_record_preview(port.handle())))
                    record_preview_pending = false;
            }
        }
        if (record && fast_record_preview && recording_buffer_size>=recording_write_chunk && !recording_write_error) {
            const auto started=Clock::now();
            auto written=drain_recording_chunk();
            storage_us+=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started).count();
            if (!written && written.error()!=pxa::Error::would_block) record=false;
        }
        paint(); return updated;
    }
    void on_background(pxa::Context&) {
        foreground = preview = photograph = record = restart = false;
        if (delete_target) { delete_target.reset(); refresh(); }
        close_microphone();
        pointer.reset(); playing = false; speaker.reset(); ++media_epoch;
        if (!loading) { playback_file.close(); video_output.reset(); }
        (void)context->window().keep_screen_on(foreground);
        port.reset(); permission.reset();
        if (!video_file) status.set("摄像头已释放");
    }
    pxa::BackAction on_back() {
        if (deleting) return pxa::BackAction::stay;
        if (delete_target) { cancel_delete(); return pxa::BackAction::stay; }
        if (album) {
            if (gallery) close_album(); else return_to_grid();
            return pxa::BackAction::stay;
        }
        if (record || video_file) {
            record=false; shutter_label.set(""); status.set("正在保存视频"); refresh();
            return pxa::BackAction::stay;
        }
        if (saving_photo) return pxa::BackAction::stay;
        return pxa::BackAction::close;
    }
    void on_stop(pxa::StopReason) { foreground=false; delete_target.reset(); ++media_epoch; (void)playback_file.close(); video_output.reset(); (void)context->window().keep_screen_on(false); port.reset(); permission.reset(); video_file.close(); recording_buffer.reset(); close_microphone(); speaker.reset(); if (playback_decoder) opus_decoder_destroy(playback_decoder); playback_decoder=nullptr; image.reset(); }
    auto camera_controls() {
        return SafeArea(environment.display(),Column(
            Row(Text("相机").font(Font::body).rgba(0xffffffffu).grow(),
                Button(orientation_label).on_click([this] { toggle_orientation(); }).font(Font::caption)
                    .height(26_dp).padding(0_dp).background(0x00000000u).rgba(0xffffffffu),
                Button(audio_label).on_click([this] {
                    if (record || video_file) { status.set("请先结束录像"); return; }
                    record_sound=!record_sound; audio_label.set(record_sound ? "录音 · 开" : "录音 · 关");
                }).height(26_dp).padding(0_dp).font(Font::caption).background(0x00000000u).rgba(0xffffffffu).visible(video_mode)
            ).gap(8_dp).fill(),
            Row(Button(profile_label).on_click([this] { next_profile(); }).font(Font::body).grow()
                    .height(26_dp).padding(0_dp).align(Align::center).justify(Justify::center)
                    .background(0x00000000u).rgba(0xffffffffu)).fill(),
            Column().fill().grow(),
            Column(
                Row(Button("照片").on_click([this] { select_mode(false); }).height(22_dp).padding(0_dp)
                        .font(Font::body).grow().align(Align::center).justify(Justify::center)
                        .background(0x00000000u).rgba(video_mode ? 0xbcc2cbffu : 0xffd87dffu),
                    Button("视频").on_click([this] { select_mode(true); }).height(22_dp).padding(0_dp)
                        .font(Font::body).grow().align(Align::center).justify(Justify::center)
                        .background(0x00000000u).rgba(video_mode ? 0xffd87dffu : 0xbcc2cbffu)).gap(8_dp).fill(),
                Row(Button(album_thumbnail ? "" : "相册").on_click([this] { open_album(); })
                        .grow().height(44_dp).padding(0_dp).align(Align::center).justify(Justify::center)
                        .font(Font::body).background(0x00000000u).rgba(0xffffffffu),
                    Button(shutter_label).on_click([this] { shutter(); }).width(58_dp).height(58_dp).padding(0_dp)
                        .align(Align::center).justify(Justify::center).font(Font::body)
                        .background(video_mode ? (record ? 0xc62935ffu : 0xf6555dffu) : 0xf4f5f7ffu)
                        .rgba(video_mode ? 0xffffffffu : 0x10151affu).border_width(3_dp)
                        .border_color(0xf4f5f7ffu).radius(29_dp),
                    Column().grow().height(44_dp)).gap(10_dp).align(Align::center).fill(),
                Text(status).font(Font::caption).text_align(TextAlign::center).rgba(0xd4d7ddffu).height(16_dp).fill()
            ).gap(3_dp).fill()
        ).gap(0_dp).padding(6_dp).fill().fill_height());
    }
    auto tile_button(size_t index, bool column=true) {
        return Button("").on_click([this,index] { open_item(index); })
            .width(Dp{tile_width}).height(Dp{tile_height}).padding(0_dp)
            .background(0x00000000u).visible(column && index<item_count);
    }
    auto grid_controls() {
        return SafeArea(environment.display(),Column(
            Row(Button("‹ 相机").on_click([this] { close_album(); }).height(24_dp).padding(0_dp)
                    .font(Font::caption).align(Align::center).background(0x00000000u).rgba(0xffffffffu),
                Text("相册").font(Font::caption).text_align(TextAlign::center).grow().rgba(0xffffffffu)
            ).fill(),
            Row(Button("照片").on_click([this] { select_mode(false); }).height(22_dp).padding(0_dp)
                    .font(Font::caption).grow().align(Align::center).justify(Justify::center)
                    .background(0x00000000u).rgba(album_video ? 0xb0b6c0ffu : 0xffd87dffu),
                Button("视频").on_click([this] { select_mode(true); }).height(22_dp).padding(0_dp)
                    .font(Font::caption).grow().align(Align::center).justify(Justify::center)
                    .background(0x00000000u).rgba(album_video ? 0xffd87dffu : 0xb0b6c0ffu)
            ).gap(8_dp).fill(),
            Column(Row(tile_button(0),tile_button(1),tile_button(2,grid_columns==3)).gap(4_dp).height(Dp{tile_height}).fill(),
                Row(tile_button(size_t(grid_columns)),tile_button(size_t(grid_columns+1)),
                    tile_button(size_t(grid_columns+2),grid_columns==3)).gap(4_dp).height(Dp{tile_height}).fill().visible(grid_rows>1)
            ).gap(4_dp).fill(),
            Row(Button("‹").on_click([this] { grid_previous(); }).width(30_dp).height(24_dp).padding(0_dp)
                    .align(Align::center).justify(Justify::center).background(0x00000000u).rgba(0xffffffffu),
                Text(page_label).font(Font::caption).text_align(TextAlign::center).grow().rgba(0xc9ced6ffu),
                Button("›").on_click([this] { grid_next(); }).width(30_dp).height(24_dp).padding(0_dp)
                    .align(Align::center).justify(Justify::center).background(0x00000000u).rgba(0xffffffffu)
            ).fill()
        ).gap(4_dp).padding(6_dp).fill().fill_height());
    }
    auto viewer_controls() {
        return SafeArea(environment.display(),Column(
            Row(Button("‹ 相册").on_click([this] { return_to_grid(); }).height(26_dp).padding(0_dp)
                    .align(Align::center).font(Font::caption).background(0x00000000u).rgba(0xffffffffu),
                Text(album_title).font(Font::caption).text_align(TextAlign::center).grow().rgba(0xffffffffu),
                Button("删除").on_click([this] { request_delete(); }).height(26_dp).padding(0_dp)
                    .font(Font::caption).background(0x00000000u).rgba(0xffb5b5ffu)
            ).fill(),
            Column().fill().grow(),
            Row(Button("‹").on_click([this] { if (newer_media) load_album(newer_media); }).grow().height(32_dp).padding(0_dp)
                    .align(Align::center).justify(Justify::center).background(0x00000000u).rgba(0xffffffffu),
                Button(shutter_label).on_click([this] { shutter(); }).width(52_dp).height(32_dp).padding(0_dp)
                    .align(Align::center).justify(Justify::center).font(Font::caption)
                    .background(0x00000050u).rgba(0xffffffffu).radius(16_dp).visible(album_video),
                Button("›").on_click([this] { if (older_media) load_album(older_media); }).grow().height(32_dp).padding(0_dp)
                    .align(Align::center).justify(Justify::center).background(0x00000000u).rgba(0xffffffffu)
            ).gap(12_dp).fill(),
            Text(status).font(Font::caption).text_align(TextAlign::center).rgba(0xc9ced6ffu).height(16_dp).fill()
        ).gap(4_dp).padding(6_dp).fill().fill_height()).visible(chrome);
    }
    auto delete_controls() {
        return SafeArea(environment.display(),Column(
            Column().grow().fill(),
            Text("删除这个文件？").font(Font::body).text_align(TextAlign::center).rgba(0xffffffffu).fill(),
            Text(delete_name).font(Font::caption).text_align(TextAlign::center).rgba(0xffffffffu).fill(),
            Row(Button("取消").on_click([this] { cancel_delete(); }).grow().height(34_dp)
                    .font(Font::body).background(0x353c46ffu).rgba(0xffffffffu),
                Button("删除").on_click([this] { confirm_delete(); }).grow().height(34_dp)
                    .font(Font::body).background(0xa6323dffu).rgba(0xffffffffu)
            ).gap(10_dp).fill().visible(!deleting),
            Text(status).font(Font::caption).text_align(TextAlign::center).rgba(0xc9ced6ffu).fill(),
            Column().grow().fill()
        ).gap(10_dp).padding(12_dp).fill().fill_height());
    }
    auto content() {
        const auto metrics=environment.display().get();
        const auto density=std::max(uint32_t(1),metrics.density_q16);
        density_q16=density;
        const auto safe=safe_rectangle(metrics);
        const auto logical=[density](int pixels) { return int(uint64_t(std::max(0,pixels))*65536/density); };
        width=std::max(80,logical(metrics.width)); height=std::max(120,logical(metrics.height));
        safe_x=logical(safe.x); safe_y=logical(safe.y); safe_width=logical(safe.width); safe_height=logical(safe.height);
        grid_columns=safe_width>=220 ? 3 : 2;
        tile_width=std::max(24,(safe_width-12-(grid_columns-1)*4)/grid_columns);
        grid_rows=safe_height<190 ? 1 : 2;
        tile_height=std::max(18,(safe_height-94-(grid_rows-1)*4)/grid_rows);
        grid_x=safe_x+6; grid_y=safe_y+60; dirty=true;
        using Controls=CameraControls<decltype(camera_controls()),decltype(grid_controls()),decltype(viewer_controls()),decltype(delete_controls())>;
        if (delete_target || deleting) return Controls(std::in_place_index<3>,delete_controls());
        if (!album) return Controls(std::in_place_index<0>,camera_controls());
        if (gallery) return Controls(std::in_place_index<1>,grid_controls());
        return Controls(std::in_place_index<2>,viewer_controls());
    }
    auto view() {
        return Stack(Canvas(canvas).on_pointer([this](const CanvasPointer& event) { pointer_event(event); }).fill().fill_height(),
            Refresh(layout_revision,[this] { return content(); })
        ).background(0x00000000u).fill().fill_height();
    }
};
PXA_APPLICATION(CameraApp)
