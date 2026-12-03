// SPDX-License-Identifier: MIT
#include "../common/media/chrome.hpp"
#include "player.hpp"
#include "../common/transfer/transfer.hpp"
#include <memory>
#include "../common/media/canvas.hpp"
#include "../common/media/repeat.hpp"
#include "pxa_clock.h"
#include "pxa_file_view.h"
#include "pxa_permission.h"
#include "pxa_storage.h"
#include <array>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace local_video {
namespace {
constexpr char grant_key[] = "video.directory";
constexpr char permission_name[] = "fs.user-directory";
constexpr char picker_purpose[] = "选择 SD 卡根目录或视频文件夹";
constexpr int path_top = 52, list_top = 96, row_height = 50;
constexpr int no_browser_damage = INT32_MAX;
constexpr size_t directory_cache_budget = 384 * 1024;
constexpr unsigned lookahead_rows = 32, directory_reads_per_tick = 12;
constexpr uint32_t hud_node = 3;
constexpr uint64_t scrub_refresh_us = 50000;
constexpr uint32_t background = 0x111820, panel = 0x1d2935, ink = 0xf1f6fb;
constexpr uint32_t muted_ink = 0xa9bbcb, accent = 0x85e0cf, accent_ink = 0x102b27;
enum Action : unsigned { choose = 1, up, playback, back, progress_bar, picture_tap, repeat, transfer_button, entry_first = 16 };
enum class Open { none, folder, video };
enum class Icon { back, play, pause, replay, repeat };
struct Entry {
    std::string name;
    uint64_t size;
    bool folder;

    size_t memory_estimate() const { return sizeof(Entry) + name.capacity() + 16; }
};

struct Hud {
    int x, y, w, h;
    bool wide;
};

bool supported(std::string_view name) {
    if (name.size() < 4 || name[name.size() - 4] != '.') return false;
    char ext[4]{};
    for (size_t i = 0; i < 3; ++i) {
        const char c = name[name.size() - 3 + i];
        ext[i] = c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
    }
    return !std::strcmp(ext, "mp4") || !std::strcmp(ext, "avi");
}
void display_time(char* out, size_t len, uint64_t us) {
    const auto seconds = static_cast<unsigned long long>(us / 1000000);
    if (seconds >= 3600) std::snprintf(out, len, "%llu:%02llu:%02llu", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else std::snprintf(out, len, "%02llu:%02llu", seconds / 60, seconds % 60);
}

void display_size(char* out, size_t len, uint64_t bytes) {
    static constexpr const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    unsigned unit = 0;
    uint64_t scale = 1;
    while (unit + 1 < std::size(units) && bytes / scale >= 1024) {
        ++unit;
        scale *= 1024;
    }
    const auto whole = static_cast<unsigned long long>(bytes / scale);
    if (unit == 0) std::snprintf(out, len, "%llu %s", whole, units[unit]);
    else std::snprintf(out, len, "%llu.%llu %s", whole,
        static_cast<unsigned long long>((bytes % scale) * 10 / scale), units[unit]);
}

class App {
public:
    Player player;
    std::unique_ptr<media::Transfer> transfer;
    unsigned transfer_revision=0;
    media::Canvas ui;
    bool dirty = true, backgrounded = false, in_player = false;
    void start(const uint8_t* data, uint32_t size);
    int event(const pxa_event_t& e);

private:
    std::string path, video_name;
    std::deque<Entry> entries;
    std::vector<int64_t> parent_scroll;
    size_t directory_cache_bytes = 0;
    unsigned first_entry = 0, selected = 0, directory_reads = directory_reads_per_tick;
    int64_t scroll_y = 0, touch_scroll_y = 0;
    int touch_list_y = 0;
    int browser_damage_top = no_browser_damage;
    uint64_t next_browser_paint = 0;
    bool reading = false, touching_list = false, scrolling = false;
    std::array<uint8_t, 16> grant{};
    uint64_t permission = 0, root = 0, directory = 0;
    uint64_t restore_request = 0, permission_request = 0, root_request = 0;
    uint64_t at_request = 0, entry_request = 0;
    Open open_kind = Open::none;
    bool picking = false, deferred_pick = false;
    media::RepeatMode repeat_mode = media::RepeatMode::off;
    media::RepeatDirectory repeat_order;
    uint64_t repeat_directory = 0, repeat_request = 0;
    bool listed_video = false, repeat_scanning = false, repeat_handled = false;
    const char* repeat_error = nullptr;
    std::string repeat_name;
    const char* notice = "选择视频所在的文件夹";
    unsigned down_hit = 0, buttons = 0;
    uint8_t pointer_id = 0;
    uint64_t position_sec = 0;
    uint64_t drag_position = 0;
    bool dragging = false, drag_paused = false;
    int bar_left = 0, bar_width = 0;
    bool show_controls = false, hud_progress_dirty = false;
    bool alpha_hud = true, hud_created = false, player_base = false;
    uint64_t next_hud_paint = 0;
    uint64_t hide_controls_at = 0, rotation_deadline = 0;
    uint32_t expected_w = 0, expected_h = 0;

    void choose_folder(bool restore);
    void load_listing(int64_t position);
    int list_height() const { return std::max(0, ui.h - list_top - 8); }
    void refresh_browser(int top = list_top) { browser_damage_top = std::min(browser_damage_top, top); }
    unsigned entry_end() const { return first_entry + unsigned(entries.size()); }
    int64_t scroll_limit() const;
    void scroll_to(int64_t position);
    bool move_list_focus(bool forward);
    void open_root();
    void request_entry();
    void open_child(Open kind, uint64_t base, const std::string& name);
    void storage_error(int status);
    void clear_listing();
    void handle(unsigned id);
    bool go_back();
    void play_file(pxa_fs_at_result_t file, bool listed, bool repeating = false);
    void cancel_repeat();
    void repeat_failed();
    void repeat_finished_video();
    void request_repeat_entry();
    void open_repeat_video(std::string name);
    bool repeat_event(const pxa_event_t& e);
    void enter_player();
    void keep_controls();
    void render();
    void draw_browser();
    bool render_player();
    bool configure_hud(const Hud* layout);
    void draw_hud(const Hud& layout, int x, int y);
    void hud_text(int x, int y, int w, int h, std::string_view text,
                  uint32_t color, uint8_t role, uint8_t align = PXA_CANVAS_ALIGN_LEFT);
    void button(unsigned id, int x, int y, int w, int h, media::ToolbarIcon icon, bool primary = false);
    void draw_chevron(int x, int y, int direction, int radius, uint32_t color);
    void draw_icon(int cx, int cy, Icon icon, uint32_t color);
    bool storage_event(const pxa_event_t& e);
};

void App::start(const uint8_t* data, uint32_t size) {
    pxa_ui_environment_t env{};
    if (pxa_ui_parse_start_environment(data, size, &env)) ui.environment(env);
    pxa_window_request_display_snapshot(token());
    pxa_clock_set_period(PXA_CLOCK_MIN_PERIOD_MS);
    player.capabilities();
    restore_request = token();
    if (pxa_storage_request_get(restore_request, grant_key, sizeof(grant_key) - 1)) restore_request = 0;
    render();
}

void App::clear_listing() {
    cancel(root_request);
    cancel(at_request);
    cancel(entry_request);
    close(directory);
    entries.clear();
    directory_cache_bytes = 0;
    if (selected == choose) dirty = true;
    first_entry = selected = 0;
    scroll_y = 0;
    reading = false;
    refresh_browser(path_top);
}

void App::storage_error(int status) {
    if (status != PXA_STATUS_CANCELLED) {
        char line[80];
        std::snprintf(line, sizeof(line), "LOCAL_VIDEO storage error=%d", status);
        pxa_log_write(PXA_LOG_LEVEL_WARN, line);
    }
    notice = status == PXA_STATUS_CANCELLED ? "已取消选择" :
        status == PXA_STATUS_DENIED ? "读取权限未获授权" :
        status == PXA_STATUS_UNSUPPORTED ? "当前固件未提供目录读取功能" :
        status == PXA_STATUS_UNAVAILABLE ? "存储不可用，请检查 SD 卡" : "无法读取，请重新选择目录";
    refresh_browser();
}

void App::choose_folder(bool restore) {
    if (permission_request || root_request || at_request || deferred_pick) return;
    cancel(restore_request);
    picking = !restore;
    if (!permission) {
        permission_request = token();
        auto status = acquire(permission_request, permission_name, "read");
        if (status) {
            permission_request = 0;
            storage_error(status);
        }
        return;
    }
    if (restore) {
        open_root();
    } else if (backgrounded) {
        deferred_pick = true;
    } else {
        root_request = token();
        auto status = pxa_fs_request_directory(root_request, permission, picker_purpose,
            sizeof(picker_purpose) - 1, PXA_FS_RIGHT_READ | PXA_FS_RIGHT_ENUMERATE, 1);
        if (status) {
            root_request = 0;
            storage_error(status);
        }
    }
}

void App::open_root() {
    root_request = token();
    const auto status = pxa_fs_request_open_grant(root_request, permission, grant.data());
    if (status) {
        root_request = 0;
        reading = false;
        storage_error(status);
    }
}
int64_t App::scroll_limit() const {
    return std::max<int64_t>(0, int64_t(entry_end()) * row_height - list_height());
}

void App::load_listing(int64_t position) {
    clear_listing();
    notice = "正在读取目录";
    reading = true;
    scroll_y = position;
    // The existing grant stays active until a fresh directory cursor is ready.
    if (path.empty()) open_root();
    else open_child(Open::folder, root, path);
}

void App::scroll_to(int64_t position) {
    if (entries.empty()) return;
    const auto limit = reading ? std::max(scroll_y, scroll_limit()) : scroll_limit();
    position = std::clamp<int64_t>(position, 0, limit);
    if (position == scroll_y) return;
    if (position < int64_t(first_entry) * row_height) load_listing(position);
    else scroll_y = position;
    refresh_browser();
}

bool App::move_list_focus(bool forward) {
    if (selected < entry_first || entries.empty()) return false;
    const int64_t index = int64_t(selected - entry_first) + (forward ? 1 : -1);
    if (index < 0 || index >= entry_end()) return false;
    const auto top = index * row_height;
    if (top < scroll_y) scroll_to(top);
    else if (top + row_height > scroll_y + list_height())
        scroll_to(top + row_height - list_height());
    selected = entry_first + unsigned(index);
    refresh_browser();
    return true;
}
void App::open_child(Open kind, uint64_t base, const std::string& name) {
    open_kind = kind;
    at_request = token();
    const uint32_t flags = PXA_FS_OPEN_READ | (kind == Open::folder ? PXA_FS_OPEN_DIRECTORY : 0);
    auto status = pxa_fs_request_open_at(at_request, base, name.c_str(), name.size(), flags);
    if (status) {
        at_request = 0;
        if (kind == Open::folder) reading = false;
        storage_error(status);
    }
}

void App::request_entry() {
    if (!reading || !directory_reads || entry_request || at_request || root_request ||
        backgrounded || in_player) return;
    const uint64_t dir = path.empty() ? root : directory;
    if (!dir) return;
    const auto needed = (scroll_y + list_height() + row_height - 1) / row_height + lookahead_rows;
    if (entry_end() >= needed) return;
    --directory_reads;
    entry_request = token();
    const auto status = pxa_fs_request_read_directory(entry_request, dir);
    if (status) {
        entry_request = 0;
        if (status != PXA_STATUS_WOULD_BLOCK && status != PXA_STATUS_BUSY) {
            reading = false;
            storage_error(status);
        }
    }
}

bool App::storage_event(const pxa_event_t& e) {
    pxa_storage_get_result_t saved{};
    if (pxa_storage_parse_get(&e, restore_request, &saved)) {
        restore_request = 0;
        if (!saved.status && saved.value.size == grant.size()) {
            std::memcpy(grant.data(), saved.value.data, grant.size());
            choose_folder(true);
        }
        return true;
    }
    pxa_permission_acquire_result_t acquired{};
    if (pxa_permission_parse_acquire(&e, permission_request, &acquired)) {
        permission_request = 0;
        if (acquired.status) storage_error(acquired.status);
        else {
            permission = acquired.handle;
            choose_folder(!picking);
        }
        return true;
    }
    pxa_permission_revoked_t revoked{};
    if (pxa_permission_parse_revoked(&e, &revoked) && revoked.name_size == sizeof(permission_name) - 1 &&
        !std::memcmp(revoked.name, permission_name, revoked.name_size)) {
        if (in_player) go_back();
        deferred_pick = false;
        clear_listing();
        cancel(permission_request);
        close(root);
        close(permission);
        path.clear();
        parent_scroll.clear();
        dirty = true;
        storage_error(PXA_STATUS_DENIED);
        return true;
    }
    pxa_fs_root_result_t granted{};
    if (pxa_fs_parse_root(&e, e.token, &granted)) {
        if (e.token != root_request) {
            close(granted.handle);
            return true;
        }
        root_request = 0;
        if (granted.status) {
            if (e.opcode == PXA_FS_OPEN_ROOT) reading = false;
            storage_error(granted.status);
            return true;
        }
        if (!root) dirty = true;
        close(root);
        root = granted.handle;
        if (e.opcode == PXA_FS_REQUEST_ACCESS) {
            clear_listing();
            path.clear();
            parent_scroll.clear();
            std::memcpy(grant.data(), granted.grant_id, grant.size());
            uint8_t packet[80];
            pxa_storage_request_set(packet, sizeof(packet), token(), grant_key, sizeof(grant_key) - 1,
                grant.data(), grant.size());
        }
        notice = "正在读取目录";
        reading = true;
        refresh_browser(path_top);
        return true;
    }
    pxa_fs_at_result_t opened{};
    if (pxa_fs_parse_open_at(&e, e.token, &opened)) {
        if (e.token != at_request) {
            close(opened.handle);
            return true;
        }
        at_request = 0;
        if (opened.status) {
            if (open_kind == Open::folder) reading = false;
            storage_error(opened.status);
        }
        else if (open_kind == Open::folder) directory = opened.handle;
        else play_file(opened, true);
        return true;
    }
    pxa_fs_directory_result_t found{};
    if (!pxa_fs_parse_directory(&e, entry_request, &found)) return false;
    entry_request = 0;
    if (found.status == PXA_STATUS_WOULD_BLOCK || found.status == PXA_STATUS_BUSY) return true;
    if (found.status) {
        reading = false;
        storage_error(found.status);
    } else if (found.end) {
        reading = false;
        if (entries.empty()) scroll_y = 0;
        else scroll_to(scroll_y);
        notice = "这个文件夹没有 AVI 或 MP4 视频";
        refresh_browser();
    } else {
        const std::string_view name(reinterpret_cast<const char*>(found.name), found.name_size);
        const bool folder = found.kind == PXA_FS_KIND_DIRECTORY;
        // FatFs returns a single question mark for inaccessible directory names.
        if (name != "?" && (folder || (found.kind == PXA_FS_KIND_REGULAR && supported(name)))) {
            const auto top = int64_t(entry_end()) * row_height;
            entries.push_back({std::string(name), found.size, folder});
            directory_cache_bytes += entries.back().memory_estimate();
            // Keep as much scroll history as the budget allows. Rows in the
            // viewport and the forward lookahead stay available during a drag.
            while (directory_cache_bytes > directory_cache_budget && entries.size() > 1 &&
                   int64_t(first_entry + 1) * row_height <= scroll_y) {
                directory_cache_bytes -= entries.front().memory_estimate();
                entries.pop_front();
                ++first_entry;
            }
            const int visible_height = list_height();
            const bool row_visible = top + row_height > scroll_y && top < scroll_y + visible_height;
            const bool scrollbar_appears = top <= visible_height && top + row_height > visible_height;
            if (row_visible || scrollbar_appears) refresh_browser();
        }
    }
    return true;
}

bool App::go_back() {
    if (transfer) {
        bool received=transfer->saved!=0;
        if(received)grant=transfer->destination();
        transfer.reset(); selected=transfer_button; dirty=true;
        if(received) {
            clear_listing();close(root);path.clear();parent_scroll.clear();
            uint8_t packet[80];
            pxa_storage_request_set(packet,sizeof(packet),token(),grant_key,sizeof(grant_key)-1,grant.data(),grant.size());
            choose_folder(true);
        }
        return true;
    }
    if (in_player) {
        cancel(at_request);
        cancel_repeat();
        dragging = false;
        in_player = false;
        if (hud_created) ui.invalidate();
        hud_created = player_base = hud_progress_dirty = false;
        player.stop();
        pxa_window_keep_screen_on(0);
        pxa_window_set_orientation(PXA_ORIENTATION_SYSTEM);
        media::tint_system_bars(pxa_canvas_rgba(background), true);
        dirty = true;
        selected = 0;
        return true;
    }
    if (path.empty()) return false;
    const auto slash = path.rfind('/');
    if (slash == std::string::npos) path.clear();
    else path.resize(slash);
    const auto position = parent_scroll.empty() ? 0 : parent_scroll.back();
    if (!parent_scroll.empty()) parent_scroll.pop_back();
    load_listing(position);
    return true;
}

void App::play_file(pxa_fs_at_result_t file, bool listed, bool repeating) {
    in_player = true;
    listed_video = listed;
    if (!listed && repeat_mode == media::RepeatMode::folder) repeat_mode = media::RepeatMode::one;
    dragging = false;
    repeat_handled = repeating;
    if (!repeating) {
        show_controls = false;
        hide_controls_at = 0;
    }
    repeat_error = nullptr;
    selected = 0;
    player.open(file);
    enter_player();
    dirty = true;
}

void App::cancel_repeat() {
    cancel(repeat_request);
    close(repeat_directory);
    repeat_order = {};
    repeat_scanning = false;
    repeat_name.clear();
}

void App::repeat_failed() {
    cancel_repeat();
    repeat_error = "无法继续目录循环";
    dirty = true;
}

void App::repeat_finished_video() {
    if (player.state != Player::State::ended) {
        // Keep automatic seek/open part of the same transition until playback resumes.
        if (player.state == Player::State::playing) repeat_handled = false;
        return;
    }
    if (dragging || repeat_handled) return;
    repeat_handled = true;
    if (repeat_mode == media::RepeatMode::one) {
        player.seek(0, false);
    } else if (repeat_mode == media::RepeatMode::folder) {
        repeat_scanning = true;
        if (repeat_directory) return;
        repeat_request = token();
        const auto result = path.empty()
            ? pxa_fs_request_open_grant(repeat_request, permission, grant.data())
            : pxa_fs_request_open_at(repeat_request, root, path.data(), path.size(),
                                   PXA_FS_OPEN_READ | PXA_FS_OPEN_DIRECTORY);
        if (result) repeat_failed();
    }
}

void App::request_repeat_entry() {
    if (!repeat_scanning || !repeat_directory || repeat_request || !directory_reads) return;
    --directory_reads;
    repeat_request = token();
    const auto status = pxa_fs_request_read_directory(repeat_request, repeat_directory);
    if (status == PXA_STATUS_BUSY || status == PXA_STATUS_WOULD_BLOCK) repeat_request = 0;
    else if (status) repeat_failed();
}

void App::open_repeat_video(std::string name) {
    repeat_scanning = false;
    if (name.empty()) return repeat_failed();
    if (name == video_name && player.can_seek()) {
        player.seek(0, false);
        return;
    }
    repeat_name = std::move(name);
    repeat_request = token();
    const auto status = pxa_fs_request_open_at(repeat_request, path.empty() ? root : directory,
        repeat_name.data(), repeat_name.size(), PXA_FS_OPEN_READ);
    if (status) repeat_failed();
}

bool App::repeat_event(const pxa_event_t& e) {
    if (!repeat_request || e.token != repeat_request || e.service != PXA_FS_SERVICE) return false;
    pxa_fs_root_result_t granted{};
    pxa_fs_at_result_t opened{};
    pxa_fs_directory_result_t found{};
    if (pxa_fs_parse_root(&e, repeat_request, &granted)) {
        repeat_request = 0;
        if (granted.status) repeat_failed();
        else repeat_directory = granted.handle;
    } else if (pxa_fs_parse_open_at(&e, repeat_request, &opened)) {
        repeat_request = 0;
        if (opened.status) repeat_failed();
        else if (repeat_scanning) repeat_directory = opened.handle;
        else {
            video_name = std::move(repeat_name);
            play_file(opened, true, true);
        }
    } else if (pxa_fs_parse_directory(&e, repeat_request, &found)) {
        repeat_request = 0;
        if (found.status == PXA_STATUS_WOULD_BLOCK || found.status == PXA_STATUS_BUSY) return true;
        if (found.status) repeat_failed();
        else if (found.end) {
            close(repeat_directory);
            auto first = std::move(repeat_order.first_name);
            repeat_order = {};
            open_repeat_video(std::move(first));
        } else if (found.kind == PXA_FS_KIND_REGULAR) {
            const std::string_view name(reinterpret_cast<const char*>(found.name), found.name_size);
            if (supported(name) && repeat_order.consider(name, found.size, video_name))
                open_repeat_video(std::string(name));
        }
    } else return false;
    return true;
}

void App::enter_player() {
    touching_list = scrolling = false;
    if (hud_created) ui.invalidate();
    hud_created = player_base = hud_progress_dirty = false;
    pxa_window_fullscreen();
    pxa_window_keep_screen_on(1);
    rotation_deadline = 0;
    const auto& window = ui.viewport.window;
    const auto& display = ui.viewport.display;
    const auto& video = player.movie.video;
    const uint32_t native_w = window.native_width ? window.native_width :
                              pxa_display_logical_width(display.width, display.height, window.rotation);
    const uint32_t native_h = window.native_height ? window.native_height :
                              pxa_display_logical_height(display.width, display.height, window.rotation);
    if (!native_w || !native_h || !video.width || !video.height) return;
    const auto fitted_area = [&](uint8_t rotation) {
        uint64_t width = pxa_display_logical_width(native_w, native_h, rotation);
        uint64_t height = pxa_display_logical_height(native_w, native_h, rotation);
        if (width * video.height > height * video.width) width = height * video.width / video.height;
        else height = width * video.height / video.width;
        return width * height;
    };
    uint8_t choice = window.rotation;
    for (uint8_t candidate = 0; candidate < 4; ++candidate) {
        if ((window.supported_rotations & (1u << candidate)) && fitted_area(candidate) > fitted_area(choice))
            choice = candidate;
    }
    if (choice != window.rotation && !pxa_window_set_rotation(choice)) {
        expected_w = pxa_display_logical_width(native_w, native_h, choice);
        expected_h = pxa_display_logical_height(native_w, native_h, choice);
        rotation_deadline = now_us() + 600000;
    }
    pxa_window_request_display_snapshot(token());
}

void App::keep_controls() {
    show_controls = dirty = true;
    hide_controls_at = now_us() + 3500000;
}

void App::handle(unsigned id) {
    if(transfer){if(id==back)go_back();return;}
    if(id==transfer_button && !in_player && !permission_request && !root_request && !at_request) {
        transfer=std::make_unique<media::Transfer>(supported, ".avi,.mp4");
        selected=back;dirty=true;return;
    }
    if (in_player) {
        if (id == back) go_back();
        else if (id == picture_tap && player.state == Player::State::playing) {
            if (show_controls) show_controls = false;
            else keep_controls();
        }
        else if (id == repeat) {
            cancel_repeat();
            repeat_error = nullptr;
            repeat_mode = media::next_repeat_mode(repeat_mode, listed_video);
            keep_controls();
        }
        else if (id == playback) {
            if (player.state == Player::State::ended) {
                cancel_repeat();
                repeat_error = nullptr;
                show_controls = false;
                hide_controls_at = 0;
                selected = 0;
                player.seek(0, false);
            } else {
                keep_controls();
                if (player.state == Player::State::failed && listed_video) {
                    cancel_repeat();
                    const auto base = path.empty() ? root : directory;
                    if (!at_request && base) open_child(Open::video, base, video_name);
                } else player.toggle();
            }
        }
        dirty = true;
        return;
    }
    if (root_request || permission_request || at_request || deferred_pick) return;
    if (id == choose) {
        choose_folder(false);
    } else if (id == up) {
        go_back();
    } else if (id >= entry_first + first_entry && id - entry_first < entry_end()) {
        const auto& entry = entries[id - entry_first - first_entry];
        if (entry.folder) {
            const auto joined = path.empty() ? entry.name : path + "/" + entry.name;
            if (joined.size() > PXA_FS_SCOPED_MAX_PATH) return storage_error(PXA_STATUS_LIMIT_EXCEEDED);
            parent_scroll.push_back(scroll_y);
            path = joined;
            load_listing(0);
        } else {
            video_name = entry.name;
            open_child(Open::video, path.empty() ? root : directory, video_name);
        }
    }
}

void App::button(unsigned id, int x, int y, int w, int h, media::ToolbarIcon icon, bool primary) {
    if (w <= 0 || h <= 0) return;
    const bool focus = selected == id;
    ui.rect(x, y, w, h, primary ? accent : focus ? 0x28444a : panel, 7);
    media::draw_toolbar_icon(ui, icon, x+w/2, y+h/2, primary ? accent_ink : focus ? accent : ink);
    ui.hit(id, x, y, w, h);
}

void App::draw_chevron(int x, int y, int direction, int radius, uint32_t color) {
    const int dx = direction * (radius / 2);
    ui.line(x - dx, y - radius, x + dx, y, color, 2);
    ui.line(x + dx, y, x - dx, y + radius, color, 2);
}

void App::draw_icon(int cx, int cy, Icon icon, uint32_t color) {
    const auto line = [&](int x1, int y1, int x2, int y2) {
        ui.line(cx + x1, cy + y1, cx + x2, cy + y2, color, 2);
    };
    switch (icon) {
    case Icon::back:
        line(-8, 0, 8, 0);
        line(-8, 0, -1, -7);
        line(-8, 0, -1, 7);
        break;
    case Icon::play:
        line(-4, -7, -4, 7);
        line(-4, -7, 7, 0);
        line(7, 0, -4, 7);
        break;
    case Icon::pause:
        ui.rect(cx - 6, cy - 8, 4, 16, color, 1);
        ui.rect(cx + 2, cy - 8, 4, 16, color, 1);
        break;
    case Icon::replay:
        // Join the arrow to the horizontal tangent at the top of the arc.
        ui.arc(cx, cy + 1, 8, 270, 555, color, 2);
        line(-5, -6, 1, -6);
        line(-5, -6, -1, -10);
        line(-5, -6, -1, -2);
        break;
    case Icon::repeat:
        line(-8, 1, -8, -5);
        line(-8, -5, 8, -5);
        line(8, -5, 4, -9);
        line(8, -5, 4, -1);
        line(8, -1, 8, 5);
        line(8, 5, -8, 5);
        line(-8, 5, -4, 1);
        line(-8, 5, -4, 9);
        if (repeat_mode == media::RepeatMode::one) line(0, -2, 0, 2);
        break;
    }
}
void App::draw_browser() {
    const int x = ui.margin(12), right = ui.w - 12, width = right - x;
    const auto total = int64_t(entry_end()) * row_height;
    const int height = reading ? list_height() : int(std::min<int64_t>(list_height(), total));
    const int bottom = list_top + height;
    ui.text(x, 12, width - 102, "本地视频", ink, 2);
    button(transfer_button, right-96, 8, 44, 34, media::ToolbarIcon::transfer);
    button(choose, right-44, 8, 44, 34, media::ToolbarIcon::folder, !root);
    ui.rect(x, path_top, width, 36, panel, 9);
    if (!path.empty()) {
        if (selected == up) ui.rect(x + 2, path_top + 1, 36, 34, accent, 10);
        ui.rect(x + 4, path_top + 3, 32, 30, 0x2b404d, 8);
        draw_chevron(x + 20, path_top + 18, -1, 6, ink);
        ui.hit(up, x, path_top, 42, 36);
    }
    const int label_x = x + (path.empty() ? 12 : 46);
    ui.text(label_x, 62, right - label_x - 10,
            path.empty() ? (root ? "已授权目录" : "SD 卡") : path.c_str(), muted_ink);
    const unsigned first_visible = std::max(first_entry, unsigned(scroll_y / row_height));
    if (first_visible >= entry_end()) {
        ui.text(x, list_top + 24, width, notice, muted_ink, 0, 1);
        return;
    }
    if (height <= 0) return;

    constexpr uint32_t list_background = 0x16212b, separator = 0x253440;
    constexpr uint32_t folder_color = 0xf0ce89, video_color = accent;
    ui.rect(x, list_top, width, height, list_background, 10);
    ui.clip(x, list_top, width, height);
    for (unsigned i = first_visible; i < entry_end(); ++i) {
        const int y = list_top + int(int64_t(i) * row_height - scroll_y);
        if (y >= bottom) break;
        const auto& entry = entries[i - first_entry];
        const unsigned id = entry_first + i;
        const int cx = x + 26, cy = y + row_height / 2;
        if (selected == id) {
            ui.rect(x + 3, y + 2, width - 6, row_height - 4, 0x294349, 8);
            ui.rect(x + 3, cy - 10, 2, 20, accent, 1);
        }
        ui.rect(cx - 16, cy - 16, 32, 32, entry.folder ? 0x3b352b : 0x203d3c, 8);
        if (entry.folder) {
            ui.rect(cx - 9, cy - 7, 8, 4, folder_color, 1);
            ui.rect(cx - 9, cy - 4, 18, 11, folder_color, 2);
            ui.text(x + 53, cy - 8, width - 86, entry.name.c_str(), ink);
            draw_chevron(right - 20, cy, 1, 4, muted_ink);
        } else {
            ui.rect(cx - 9, cy - 7, 18, 14, video_color, 3);
            const uint32_t triangle = 0x203d3c;
            ui.line(cx - 2, cy - 3, cx - 2, cy + 3, triangle);
            ui.line(cx - 2, cy - 3, cx + 4, cy, triangle);
            ui.line(cx + 4, cy, cx - 2, cy + 3, triangle);
            ui.text(x + 53, cy - 17, width - 65, entry.name.c_str(), ink);
            char size[32];
            display_size(size, sizeof(size), entry.size);
            ui.text(x + 53, cy + 2, width - 65, size, muted_ink);
        }
        if (i + 1 < entry_end()) ui.rect(x + 53, y + row_height - 1, width - 65, 1, separator);
        const int visible_top = std::max(list_top, y);
        ui.hit(id, x, visible_top, width, std::min(bottom, y + row_height) - visible_top);
    }
    ui.unclip();
    const int track = height - 12;
    if (total > height && track >= 16) {
        const int thumb = std::max(16, int(track * int64_t(height) / total));
        const int offset = int((track - thumb) * std::min(scroll_y, total - height) / (total - height));
        ui.rect(right - 5, list_top + 6 + offset, 2, thumb, 0x6a8290, 1);
    }
}

void App::hud_text(int x, int y, int w, int h, std::string_view text,
                   uint32_t color, uint8_t role, uint8_t align) {
    if (w <= 0 || h <= 0 || text.empty()) return;
    const auto& origin = ui.viewport.content;
    ui.clip(x, y, w, h);
    pxa_canvas_text_box_role(&ui.frame, x + origin.x, y + origin.y, align == PXA_CANVAS_ALIGN_LEFT ? 4096 : w, h,
        pxa_canvas_rgba(color), role, align, PXA_CANVAS_TEXT_ALIGN_MIDDLE,
        text.data(), text.size());
    ui.unclip();
}

void App::draw_hud(const Hud& layout, int x, int y) {
    using State = Player::State;
    const auto state = player.state;
    const auto duration = player.movie.duration;
    const auto pos = std::min(duration, dragging ? drag_position : player.position());
    position_sec = pos / 1000000;
    ui.rect(x, y, layout.w, layout.h, background, 12);

    if (duration && layout.w > 40) {
        constexpr int inset = 13, track_y = 10;
        const int width = layout.w - 2 * inset;
        const int progress = int(double(pos) * width / duration);
        ui.rect(x + inset, y + track_y - 1, width, 3, 0x344453, 1);
        ui.rect(x + inset, y + track_y - 1, progress, 3, accent, 1);
        if (player.can_seek()) {
            bar_left = layout.x + inset;
            bar_width = width;
            ui.circle(x + inset + progress, y + track_y, dragging ? 6 : 4, accent);
            ui.hit(progress_bar, layout.x + 5, layout.y, layout.w - 10, 21);
        }
    }

    const auto hud_button = [&](unsigned id, int left, Icon icon, bool primary) {
        constexpr int size = 36;
        const int top = layout.wide ? 18 : 28;
        ui.rect(x + left, y + top, size, size, primary ? accent : selected == id ? 0x28444a : panel, 11);
        draw_icon(x + left + size / 2, y + top + size / 2, icon, primary ? accent_ink : ink);
        ui.hit(id, layout.x + left - 2, layout.y + std::max(21, top - 2), size + 4, size + 4);
    };
    hud_button(back, 8, Icon::back, false);
    const bool has_playback = state == State::playing || state == State::paused ||
                              state == State::ended || state == State::failed;
    if (has_playback) {
        const auto icon = state == State::playing ? Icon::pause :
                          state == State::paused ? Icon::play : Icon::replay;
        hud_button(playback, layout.w - 44, icon, true);
    }
    hud_button(repeat, layout.w - (has_playback ? 86 : 44), Icon::repeat,
               repeat_mode != media::RepeatMode::off);

    char timing[64];
    std::string_view caption;
    const bool status = at_request || repeat_error || repeat_request || repeat_scanning ||
                        !player.presented || state == State::failed || state == State::seeking;
    if (status) {
        if (repeat_error) caption = repeat_error;
        else if (repeat_request || repeat_scanning) caption = "正在打开下一个视频";
        else caption = at_request || !*player.message ? "正在读取视频" : player.message;
    } else if (duration) {
        char elapsed[20], total[20];
        display_time(elapsed, sizeof(elapsed), pos);
        display_time(total, sizeof(total), duration);
        std::snprintf(timing, sizeof(timing), "%s / %s%s", elapsed, total, player.muted ? " · 静音" : "");
        caption = timing;
    }
    constexpr int title_left = 55;
    const int content_right = layout.w - (has_playback ? 94 : 52);
    const int caption_width = caption.empty() ? 0 : status || player.muted || duration >= 3600000000 ? 152 : 104;
    if (layout.wide) {
        const int caption_left = content_right - caption_width;
        hud_text(x + title_left, y + 18, caption_left - title_left - 8, 36,
                 video_name, ink, PXA_CANVAS_FONT_BODY);
        hud_text(x + caption_left, y + 18, caption_width, 36,
                 caption, muted_ink, PXA_CANVAS_FONT_CAPTION, PXA_CANVAS_ALIGN_RIGHT);
    } else {
        hud_text(x + title_left, y + 17, content_right - title_left, 34,
                 video_name, ink, PXA_CANVAS_FONT_BODY);
        hud_text(x + title_left, y + 49, content_right - title_left, 23,
                 caption, muted_ink, PXA_CANVAS_FONT_CAPTION);
    }
}

bool App::configure_hud(const Hud* layout) {
    const auto& rect = ui.viewport.content;
    pxa_ui_transaction_t tx{};
    if (!pxa_ui_transaction_begin(&tx, ++ui.generation, PXA_UI_TRANSACTION_PATCH,
                                  ui.scratch, sizeof(ui.scratch))) return false;
    const bool prepared = layout ?
        pxa_ui_create(&tx, hud_node, 1, 0, PXA_UI_NODE_CANVAS) &&
        pxa_ui_set_u8(&tx, hud_node, PXA_UI_PROPERTY_COMPOSITION, PXA_UI_COMPOSITION_ALPHA_OVERLAY) &&
        pxa_ui_set_u8(&tx, hud_node, PXA_UI_PROPERTY_POSITION, 1) &&
        pxa_ui_set_rgba(&tx, hud_node, PXA_UI_PROPERTY_BACKGROUND, 0) &&
        pxa_ui_set_length(&tx, hud_node, PXA_UI_PROPERTY_X, PXA_UI_LENGTH_PX, rect.x + layout->x) &&
        pxa_ui_set_length(&tx, hud_node, PXA_UI_PROPERTY_Y, PXA_UI_LENGTH_PX, rect.y + layout->y) &&
        pxa_ui_set_length(&tx, hud_node, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_PX, layout->w) &&
        pxa_ui_set_length(&tx, hud_node, PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, layout->h) :
        pxa_ui_remove(&tx, hud_node);
    if (!prepared || !pxa_ui_transaction_commit(&tx)) {
        if (tx.active) pxa_ui_transaction_cancel(&tx);
        return false;
    }
    ui.ui_generation = ui.generation;
    hud_created = layout != nullptr;
    return true;
}

bool App::render_player() {
    using State = Player::State;
    const auto& rect = ui.viewport.content;
    const auto& display = ui.viewport.display;
    if (rotation_deadline && display.width == expected_w && display.height == expected_h) rotation_deadline = 0;
    if (!rotation_deadline && display.width <= UINT16_MAX && display.height <= UINT16_MAX)
        player.set_area({0, 0, uint16_t(display.width), uint16_t(display.height)});
    if (!ui.initialized) hud_created = player_base = false;

    const int margin = ui.margin(12);
    const bool wide = ui.w >= 520;
    const int height = wide ? 59 : 78;
    const Hud layout{margin, std::max(0, ui.h - height - 8), ui.w - margin - 12, std::min(ui.h, height), wide};
    const bool automatic_restart = repeat_handled && repeat_mode != media::RepeatMode::off &&
                                   !repeat_error && player.state != State::failed && player.state != State::paused;
    const bool visible = layout.w > 95 && layout.h >= 36 &&
        (show_controls || dragging || (player.state != State::playing && !automatic_restart));
    bar_width = 0;
    ui.hit(picture_tap, 0, 0, ui.w, ui.h);

    // Keep the retained base black. The isolated overlay bounds the host's
    // color and alpha buffers to the visible panel and leaves the base clean.
    if (alpha_hud && player.presented && player.state != State::failed) {
        if (!player_base) {
            if (!ui.present()) return false;
            player_base = true;
        }
        if (!visible) {
            if (hud_created && !configure_hud(nullptr)) return false;
            player.set_overlay(0, UINT16_MAX);
            return true;
        }
        if (hud_created || configure_hud(&layout)) {
            pxa_canvas_begin(&ui.frame, ui.data, sizeof(ui.data));
            draw_hud(layout, -rect.x, -rect.y);
            uint8_t initialized = 1;
            if (pxa_canvas_present_regions(hud_node, &ui.frame, &ui.generation, &initialized,
                    0, ui.scratch, sizeof(ui.scratch), ui.scratch, sizeof(ui.scratch), nullptr, 0)) {
                player.set_overlay(0, UINT16_MAX);
                return true;
            }
        }
        alpha_hud = false;
        pxa_log_write(PXA_LOG_LEVEL_INFO, "LOCAL_VIDEO using opaque HUD");
        ui.begin(rect.w, rect.h, 0);
        ui.hit(picture_tap, 0, 0, ui.w, ui.h);
    }

    if (hud_created && !configure_hud(nullptr)) ui.invalidate();
    hud_created = player_base = false;
    uint16_t bottom = UINT16_MAX;
    if (visible) {
        // Older hosts can reserve opaque rows instead of composing a layer.
        ui.rect(0, layout.y, ui.w, ui.h - layout.y, 0);
        draw_hud(layout, layout.x, layout.y);
        bottom = uint16_t(std::clamp(int64_t(rect.y + layout.y) * ui.density / 65536,
                                     int64_t(0), int64_t(UINT16_MAX)));
    }
    const pxa_canvas_dirty_rect_t damage{rect.x, rect.y + layout.y, rect.w, rect.h - layout.y};
    const bool partial = !dirty && visible && hud_progress_dirty;
    if (!ui.present(partial ? &damage : nullptr, partial ? 1 : 0)) return false;
    player.set_overlay(0, bottom);
    return true;
}

void App::render() {
    const auto& rect = ui.viewport.content;
    ui.begin(rect.w, rect.h, in_player ? 0 : background);
    if (in_player) {
        if (render_player()) {
            dirty = hud_progress_dirty = false;
            next_hud_paint = now_us() + scrub_refresh_us;
        }
        return;
    }
    if (!reading && scroll_y > scroll_limit()) scroll_to(scroll_y);
    if(transfer) {
        const int left = ui.margin(10);
        const int width = ui.w - left - 10;
        ui.rect(left, 3, width, 39, panel, 9);
        button(back, left + 2, 6, 42, 33, media::ToolbarIcon::back);
        hud_text(left + 54, 3, width - 64, 39, "局域网传输", ink, PXA_CANVAS_FONT_TITLE);
        if(!transfer->code.empty()) {
            int modules=qrcodegen_getSize(transfer->qr.data())+8;
            int scale=std::clamp((ui.h-112)/modules,1,5);
            auto origin=ui.viewport.content;
            transfer->draw_qr(origin.x+(ui.w-modules*scale)/2,origin.y+44,scale,ui.density,[&](int x,int y,int w,int h,bool white){
                ui.rect(x-origin.x,y-origin.y,w,h,white?0xffffff:0);
            });
            ui.text(4,ui.h-60,ui.w-8,transfer->address.c_str(),ink,0,1);
            std::string pairing="配对码 "+transfer->code;
            ui.text(4,ui.h-32,ui.w-8,pairing.c_str(),accent,0,1);
        } else {
            const int top = std::max(48, (ui.h - 48) / 2);
            ui.rect(left, top, width, 48, panel, 10);
            hud_text(left + 8, top, width - 16, 48, transfer->message, ink,
                     PXA_CANVAS_FONT_BODY, PXA_CANVAS_ALIGN_CENTER);
        }
    } else draw_browser();
    const bool partial = !dirty && browser_damage_top < rect.h;
    const int top = partial ? browser_damage_top : 0;
    const pxa_canvas_dirty_rect_t damage{rect.x, rect.y + top, rect.w, rect.h - top};
    if (ui.present(partial ? &damage : nullptr, partial ? 1 : 0)) {
        dirty = false;
        browser_damage_top = no_browser_damage;
        next_browser_paint = now_us() + PXA_CLOCK_MIN_PERIOD_MS * 1000;
    }
}
int App::event(const pxa_event_t& e) {
    const auto state = player.state;
    const auto frames = player.presented;
    const bool was_muted = player.muted;
    pxa_file_view_t view{};
    bool handled_transfer=transfer ? transfer->event(e) : media::Transfer::orphan(e);
    if (!handled_transfer && pxa_file_view_parse(&e, &view)) {
        transfer.reset();
        if (view.file.status == PXA_STATUS_OK) {
            cancel(at_request);
            const std::string_view name(view.name, view.name_size);
            if (supported(name)) {
                cancel_repeat();
                video_name.assign(name);
                play_file(view.file, false);
            } else {
                close(view.file.handle);
                storage_error(PXA_STATUS_UNSUPPORTED);
            }
        } else {
            storage_error(view.file.status);
        }
        dirty = true;
    } else if (!handled_transfer && !repeat_event(e) && !player.event(e)) storage_event(e);
    pxa_window_snapshot_t window{};
    if (pxa_window_parse_snapshot(&e, e.token, &window) || pxa_window_parse_metrics_changed(&e, &window)) {
        ui.window(window);
        dirty = true;
    }
    pxa_ui_environment_t env{};
    if (pxa_ui_parse_environment_event(&e, &env)) {
        ui.environment(env);
        dirty = true;
    }
    uint8_t lifecycle;
    if (pxa_lifecycle_parse(&e, &lifecycle)) {
        backgrounded = lifecycle == PXA_SYSTEM_LIFECYCLE_BACKGROUND;
        down_hit = buttons = 0;
        dragging = touching_list = scrolling = false;
        if (backgrounded) {
            if(transfer && !transfer->pause_for_prompt())go_back();
            cancel_repeat();
            player.suspend();
            pxa_clock_set_period(0);
        } else {
            if (!in_player) media::tint_system_bars(pxa_canvas_rgba(background), true);
            if(transfer)transfer->resume();
            pxa_clock_set_period(PXA_CLOCK_MIN_PERIOD_MS);
            if (deferred_pick) {
                deferred_pick = false;
                choose_folder(false);
            }
            dirty = true;
        }
    }
    if (pxa_window_is_back_requested(&e) && !go_back()) return PXA_EVENT_UNHANDLED;
    pxa_ui_pointer_data_t pointer{};
    if (!backgrounded && pxa_ui_parse_pointer(&e, &pointer) && pointer.node == 2) {
        const int x = pointer.x - ui.viewport.content.x, y = pointer.y - ui.viewport.content.y;
        const unsigned id = ui.find(x, y);
        if (pointer.phase == PXA_POINTER_DOWN && pointer.generation == ui.ui_generation) {
            down_hit = id;
            pointer_id = pointer.pointer_id;
            touching_list = !transfer && !in_player && x >= ui.margin(12) && x < ui.w - 12 &&
                            y >= list_top && y < list_top + list_height();
            scrolling = false;
            if (touching_list) {
                touch_list_y = y;
                touch_scroll_y = scroll_y;
            }
            if (id == progress_bar && bar_width > 0 && player.can_seek()) {
                cancel_repeat();
                repeat_error = nullptr;
                keep_controls();
                dragging = true;
                drag_paused = player.paused();
            }
        }
        if (touching_list && pointer.pointer_id == pointer_id && pointer.phase != PXA_POINTER_DOWN) {
            const int delta = touch_list_y - y;
            if (pointer.phase != PXA_POINTER_CANCEL && (scrolling || std::abs(delta) >= 6)) {
                scrolling = true;
                down_hit = 0;
                scroll_to(touch_scroll_y + delta);
            }
            if (pointer.phase == PXA_POINTER_UP || pointer.phase == PXA_POINTER_CANCEL)
                touching_list = scrolling = false;
        }
        if (dragging && pointer.pointer_id == pointer_id) {
            if (bar_width > 0) {
                const auto fraction = double(std::clamp(x - bar_left, 0, bar_width)) / bar_width;
                drag_position = uint64_t(fraction * double(player.movie.duration));
            }
            if (pointer.phase == PXA_POINTER_UP || pointer.phase == PXA_POINTER_CANCEL) {
                dragging = false;
                down_hit = 0;
                if (pointer.phase == PXA_POINTER_UP) player.seek(drag_position, drag_paused);
                keep_controls();
            }
            hud_progress_dirty = true;
        } else if (pointer.pointer_id == pointer_id && pointer.phase == PXA_POINTER_UP) {
            const auto pressed = down_hit;
            down_hit = 0;
            if (pressed && id == pressed) handle(id);
        } else if (pointer.pointer_id == pointer_id && pointer.phase == PXA_POINTER_CANCEL) down_hit = 0;
    }
    pxa_ui_controller_data_t controller{};
    if (!backgrounded && pxa_ui_parse_controller(&e, &controller) && controller.controller == 0) {
        const auto pressed = controller.buttons & ~buttons;
        buttons = controller.buttons;
        if (pressed & PXA_CONTROLLER_B) {
            if (!go_back()) return PXA_EVENT_UNHANDLED;
        } else if (pressed & PXA_CONTROLLER_A) {
            if (selected) handle(selected);
            else handle(in_player ? playback : choose);
        } else if (in_player && player.can_seek() && (pressed & (PXA_CONTROLLER_LEFT | PXA_CONTROLLER_RIGHT))) {
            cancel_repeat();
            repeat_error = nullptr;
            const auto current = player.position();
            const auto target = pressed & PXA_CONTROLLER_LEFT ? current - std::min<uint64_t>(current, 10000000) :
                                current + 10000000;
            keep_controls();
            player.seek(target, player.paused());
        } else if ((pressed & (PXA_CONTROLLER_UP | PXA_CONTROLLER_DOWN |
                               PXA_CONTROLLER_LEFT | PXA_CONTROLLER_RIGHT)) && ui.count) {
            const bool forward = pressed & (PXA_CONTROLLER_DOWN | PXA_CONTROLLER_RIGHT);
            if (in_player || !(pressed & (PXA_CONTROLLER_UP | PXA_CONTROLLER_DOWN)) || !move_list_focus(forward)) {
                unsigned i = 0;
                while (i < ui.count && ui.hits[i].id != selected) ++i;
                selected = ui.hits[(i == ui.count ? 0 : (i + (forward ? 1 : ui.count - 1)) % ui.count)].id;
                dirty = true;
            }
        }
    }
    if (!backgrounded) {
        uint64_t tick;
        const bool clock_tick = pxa_clock_parse_tick(&e, &tick);
        if (transfer) {
            if(clock_tick)transfer->tick();
            if(transfer_revision!=transfer->revision){dirty=true;transfer_revision=transfer->revision;}
        }
        if (clock_tick) directory_reads = directory_reads_per_tick;
        if (clock_tick ||
            (e.service == PXA_VIDEO_SERVICE && e.opcode == PXA_VIDEO_DECODE_READY)) player.tick();
        if (in_player) repeat_finished_video();
        if (rotation_deadline && now_us() >= rotation_deadline) {
            rotation_deadline = 0;
            dirty = true;
        }
        if (clock_tick && in_player && show_controls && !dragging && player.state == Player::State::playing) {
            if (now_us() >= hide_controls_at) {
                show_controls = false;
                selected = 0;
                dirty = true;
            } else if (player.position() / 1000000 != position_sec) {
                hud_progress_dirty = true;
            }
        }
        if (state != player.state || (!frames && player.presented) || was_muted != player.muted) dirty = true;
        if (dirty || (in_player && hud_progress_dirty && now_us() >= next_hud_paint) ||
            (!in_player && browser_damage_top != no_browser_damage && now_us() >= next_browser_paint))
            render();
        // Scroll and paint work get to run before the next storage import.
        if(!transfer)request_entry();
        request_repeat_entry();
    }
    return PXA_EVENT_HANDLED;
}

App app;
}
}

extern "C" int32_t pxa_app_start(const uint8_t* data, uint32_t size) {
    local_video::app.start(data, size);
    return 0;
}
extern "C" int32_t pxa_app_on_event(const uint8_t* data, uint32_t size) {
    pxa_event_t e{};
    if (!pxa_parse_event(data, size, &e)) return PXA_EVENT_UNHANDLED;
    return local_video::app.event(e);
}
extern "C" void pxa_app_stop(uint32_t) {
    local_video::app.player.stop();
}
