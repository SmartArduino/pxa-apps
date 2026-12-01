// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace local_video {
enum class Codec { none, h264, mjpeg, aac, pcm };
enum class Result { ok, end, retry, invalid, unsupported, io };
struct Reader {
    uint64_t size = 0;
    virtual Result read(uint64_t offset, uint8_t* data, size_t length) = 0;
};

struct Sample {
    uint64_t offset = 0, pts = 0;
    uint32_t size = 0;
    bool key = true;
};

struct Box {
    uint64_t data = 0, end = 0;
    uint32_t type = 0;
    uint64_t size() const { return end - data; }
};
constexpr uint32_t tag(const char* chars) {
    return (uint32_t(uint8_t(chars[0])) << 24) | (uint32_t(uint8_t(chars[1])) << 16) |
           (uint32_t(uint8_t(chars[2])) << 8) | uint8_t(chars[3]);
}

struct Track {
    Codec codec = Codec::none;
    uint32_t width = 0, height = 0, scale = 0;
    uint8_t nal_length = 0, channels = 0, aac_rate = 0;
    uint64_t duration = 0, edit_start = 0, edit_delay = 0;
    std::vector<uint8_t> parameters;

    // ISO BMFF tables stay on the card. The cursor advances in decode order.
    Box sizes, chunks, mappings, timing, composition, sync;
    uint32_t count = 0, fixed_size = 0, chunk_count = 0, map_count = 0;
    uint32_t time_count = 0, composition_count = 0, sync_count = 0;
    struct Cursor {
        uint32_t index = 0, chunk = 0, mapping = 0, in_chunk = 0;
        uint32_t time_run = 0, time_left = 0, delta = 0, cts_run = 0, cts_left = 0;
        uint32_t sync_run = 0, next_sync = 0;
        int64_t cts = 0;
        uint64_t dts = 0, offset = 0;
    } cursor;
    bool wide_offsets = false, signed_cts = false;
    Result next(Reader& file, Sample& sample);
    uint64_t time(uint64_t media_pts) const;
};

struct Movie {
    Track video, audio;
    bool avi = false;
    uint64_t duration = 0;
    uint32_t frame_scale = 0, frame_rate = 0;
    Result open(Reader& file);
    Result next(Reader& file, Sample& sample);
    Result next_audio(Reader& file, Sample& sample);
    uint64_t avi_pts(uint64_t index) const;
    void begin_seek(uint64_t target);
    Result seek_step(Reader& file);
    uint64_t seek_time() const { return seek_pts; }
    uint64_t seek_frame() const { return seek_base_frame; }

private:
    Result open_mp4(Reader& file);
    Result open_avi(Reader& file);
    struct AviCursor {
        uint64_t riff_end = 0, next_riff = 0, offset = 0, units = 0;
        std::array<uint64_t, 8> ends{}, resumes{};
        unsigned depth = 0;
    };
    AviCursor picture, sound, avi_start;
    unsigned video_stream = 100, audio_stream = 100;
    Result next_avi(Reader& file, AviCursor& cursor, unsigned stream,
                    bool pcm, Sample& sample);
    struct Cue {
        Track::Cursor mp4;
        AviCursor avi;
    };
    Cue capture(bool pcm) const;
    void restore(bool pcm, const Cue& cue);
    Cue seek_key, seek_picture;
    uint64_t seek_target = 0, seek_pts = 0, seek_key_pts = 0, seek_latest = 0, seek_base_frame = 0;
    bool seek_video_done = false, seek_have_key = false, seek_have_picture = false;
};

// Writes a Video IO packet with 16 bytes reserved for its transport header.
bool frame_avc(std::vector<uint8_t>& input, uint8_t nal_length,
               std::vector<uint8_t>& expanded, size_t limit);
}
