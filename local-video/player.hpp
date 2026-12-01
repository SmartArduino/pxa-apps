// SPDX-License-Identifier: MIT
#pragma once
#include "demux.hpp"
#include "pxa.h"
#include "pxa_fs_roots.h"
#include "pxa_video.h"

namespace local_video {
uint64_t token();
void close(uint64_t& handle);
void cancel(uint64_t& request);
int32_t acquire(uint64_t request, const char* name, const char* scope);
uint64_t now_us();

class CardFile final : public Reader {
    static constexpr size_t page_bytes = 4096;
    struct Page {
        uint64_t base = UINT64_MAX;
        uint64_t use = 0;
        std::array<uint8_t, page_bytes + PXA_FS_READ_AT_HEADER_BYTES> data{};
    };
    std::array<Page, 12> pages{};
    std::array<uint8_t, PXA_FS_READ_AT_MAX_BYTES + PXA_FS_READ_AT_HEADER_BYTES> bulk{};
    uint32_t bulk_limit = PXA_FS_READ_AT_MAX_BYTES;
    uint64_t cookie = 0;

public:
    uint64_t handle = 0;
    void reset();
    Result read(uint64_t offset, uint8_t* out, size_t bytes) override;
    Result read_packet(uint64_t offset, uint8_t* data, uint32_t bytes);
};

struct Area {
    uint16_t x = 0, y = 0, w = 0, h = 0;
    bool operator==(const Area&) const = default;
};

class Player {
public:
    enum class State { closed, opening, playing, paused, seeking, ended, failed };
    State state = State::closed;
    const char* message = "";
    bool muted = false;
    Movie movie;
    uint64_t presented = 0;

    void capabilities();
    void open(pxa_fs_at_result_t file);
    void stop();
    void toggle();
    void seek(uint64_t target, bool stay_paused);
    bool can_seek() const;
    bool paused() const { return state == State::paused || (state == State::seeking && seek_paused); }
    void suspend();
    void set_area(Area new_area);
    void set_overlay(uint16_t top, uint16_t bottom);
    void tick();
    bool event(const pxa_event_t& e);
    uint64_t position() const;

private:
    CardFile file;
    Area area, output, video_rect;
    pxa_video_capability_t caps[3]{};
    uint64_t cap_request = 0, decoder_request = 0, surface_request = 0, layer_request = 0;
    bool cap_ready = false;
    uint64_t decoder = 0, surface = 0;
    uint64_t audio_permission = 0, permission_request = 0, audio_request = 0, gain_request = 0, audio = 0;
    uint64_t audio_query = 0, next_audio_query = 0, audio_base = 0, audio_start = 0;
    uint32_t packet_limit = 0;
    std::vector<uint8_t> input, expanded, encoded;
    std::array<uint8_t, 3840> pcm{};
    Sample audio_sample{};
    uint32_t audio_bytes = 0;
    uint64_t clock_start = 0, offset = 0, frame_pts = 0, last_pts = 0;
    uint64_t decoded = 0, finish_at = 0, avi_frame = 0, decode_us = 0, dropped = 0;
    uint64_t play_started = 0, last_report = 0, shown_pts = 0, jpeg_time = 0;
    uint8_t surface_slots = 3;
    uint16_t overlay_top = 0, overlay_bottom = UINT16_MAX;
    bool full_surface = true;
    bool queued = false, asynchronous = true, async_confirmed = false, poll_frame = true, ordered = true;
    bool input_end = false, video_end = false, picture = false, staged = false;
    bool audio_end = false, audio_finishing = false, resize_frame = false;
    bool indexing = false, seek_paused = false, timeline = false, audio_has_base = false, audio_clock = false;

    void open_decoder();
    void create_surface();
    void apply_overlay();
    void fail(const char* reason, int status = 0);
    void release_movie();
    void setup_audio();
    void open_audio();
    void stop_audio();
    void mute(int status);
    void pump_audio();
    void accept(const pxa_video_frame_t& frame);
    void pump_video();
    void decode_next();
    void pump_seek();
    bool load_parameters();
    void report(const char* action);
    void submit(uint8_t* bytes, size_t size, uint64_t pts);
};
}
