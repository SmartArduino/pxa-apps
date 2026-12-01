// SPDX-License-Identifier: MIT
#include "player.hpp"
#include "pxa_audio.h"
#include "pxa_clock.h"
#include "pxa_permission.h"
#include "pxa_surface.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace local_video {
uint64_t token() {
    static uint64_t serial = 0;
    return ++serial;
}
void close(uint64_t& handle) {
    if (handle) pxa_close_handle(handle);
    handle = 0;
}
void cancel(uint64_t& request) {
    if (request) pxa_cancel(request);
    request = 0;
}
int32_t acquire(uint64_t request, const char* name, const char* scope) {
    uint8_t packet[160];
    uint32_t size;
    if (!pxa_permission_build(packet, sizeof(packet), PXA_PERMISSION_ACQUIRE, request,
            name, std::strlen(name), reinterpret_cast<const uint8_t*>(scope), std::strlen(scope), &size))
        return PXA_STATUS_INVALID_ARGUMENT;
    return pxa_control_packet(packet, size);
}
uint64_t now_us() {
    timespec time{};
    clock_gettime(CLOCK_MONOTONIC, &time);
    return uint64_t(time.tv_sec) * 1000000 + time.tv_nsec / 1000;
}
void CardFile::reset() {
    close(handle);
    size = cookie = 0;
    bulk_limit = PXA_FS_READ_AT_MAX_BYTES;
    for (auto& page : pages) page.base = UINT64_MAX;
}
Result CardFile::read(uint64_t at, uint8_t* out, size_t bytes) {
    if (at > size || bytes > size - at) return Result::invalid;
    const bool media = bytes >= page_bytes * 2;
    while (bytes) {
        if (media && bulk_limit > page_bytes) {
            const auto length = uint32_t(std::min<size_t>(bytes, bulk_limit));
            const int32_t n = pxa_fs_read_at(handle, at, ++cookie, bulk.data(),
                                           length + PXA_FS_READ_AT_HEADER_BYTES);
            if (n == PXA_STATUS_INVALID_ARGUMENT || n == PXA_STATUS_LIMIT_EXCEEDED) {
                bulk_limit = page_bytes;
                continue;
            }
            if (n != int32_t(length)) return Result::io;
            std::memcpy(out, bulk.data() + PXA_FS_READ_AT_HEADER_BYTES, length);
            at += length;
            out += length;
            bytes -= length;
            continue;
        }
        const auto base = at - at % page_bytes;
        Page* page = nullptr;
        for (auto& item : pages) {
            if (item.base == base) {
                page = &item;
                break;
            }
        }
        const auto use = ++cookie;
        if (!page) {
            // Keep the table pages hot while large compressed samples stream
            // through a dedicated page.
            page = &pages.back();
            if (!media) {
                page = &*std::min_element(pages.begin(), pages.end() - 1,
                    [](const Page& a, const Page& b) {
                        if ((a.base == UINT64_MAX) != (b.base == UINT64_MAX))
                            return a.base == UINT64_MAX;
                        return a.use < b.use;
                    });
            }
            page->base = UINT64_MAX;
            const auto available = uint32_t(std::min<uint64_t>(page_bytes, size - base));
            const auto n = pxa_fs_read_at(handle, base, use, page->data.data(),
                         available + PXA_FS_READ_AT_HEADER_BYTES);
            if (n != int32_t(available)) return Result::io;
            page->base = base;
        }
        page->use = use;
        const size_t inner = at - base;
        const auto length = std::min(bytes, page_bytes - inner);
        std::memcpy(out, page->data.data() + PXA_FS_READ_AT_HEADER_BYTES + inner, length);
        at += length;
        bytes -= length;
        out += length;
    }
    return Result::ok;
}

Result CardFile::read_packet(uint64_t at, uint8_t* data, uint32_t bytes) {
    if (at > size || bytes > size - at) return Result::invalid;
    for (uint32_t filled = 0; filled < bytes;) {
        const auto length = std::min(bytes - filled, bulk_limit);
        uint8_t header[PXA_FS_READ_AT_HEADER_BYTES];
        // Each later request borrows the preceding bytes for its IO header.
        // Restore those bytes before handing the contiguous JPEG to Video.
        if (filled) std::memcpy(header, data + filled, sizeof(header));
        const auto n = pxa_fs_read_at(handle, at + filled, ++cookie, data + filled,
                                      length + sizeof(header));
        if (filled) std::memcpy(data + filled, header, sizeof(header));
        if ((n == PXA_STATUS_INVALID_ARGUMENT || n == PXA_STATUS_LIMIT_EXCEEDED) &&
            bulk_limit > page_bytes) {
            bulk_limit = page_bytes;
            continue;
        }
        if (n != int32_t(length)) return Result::io;
        filled += length;
    }
    return Result::ok;
}

void Player::capabilities() {
    cap_request = token();
    if (pxa_video_request_capability(cap_request, 0)) {
        cap_request = 0;
        cap_ready = true;
    }
}

void Player::open(pxa_fs_at_result_t at) {
    stop();
    if (!(at.features & PXA_FS_FILE_FEATURE_READ_AT)) {
        close(at.handle);
        fail("当前固件不支持从此存储流式读取");
        return;
    }
    state = State::opening;
    message = "正在读取视频";
    file.handle = at.handle;
    file.size = at.size;
    const auto status = movie.open(file);
    if (status == Result::ok) {
        if (cap_ready) open_decoder();
    } else {
        fail(status == Result::io ? "读取失败，请检查 SD 卡" :
             status == Result::unsupported ? "此文件的视频格式不受支持" : "视频文件不完整或已损坏");
    }
}

void Player::open_decoder() {
    const auto index = movie.video.codec == Codec::h264 ? PXA_VIDEO_H264 : PXA_VIDEO_MJPEG;
    const auto& cap = caps[index];
    if (!cap.count) return fail("当前设备未提供该视频解码器");
    const auto w = movie.video.width, h = movie.video.height;
    if (w > cap.max_width || h > cap.max_height || uint64_t(w) * h > cap.max_pixels)
        return fail("视频分辨率超过设备限制");
    packet_limit = std::min<uint32_t>(cap.max_packet_bytes, 1024u * 1024u);
    decoder_request = token();
    const auto status = pxa_video_request_open(decoder_request, cap.index, w, h);
    if (status) fail("无法打开视频解码器", status);
}

void Player::release_movie() {
    cancel(decoder_request);
    cancel(surface_request);
    cancel(layer_request);
    stop_audio();
    close(decoder);
    close(surface);
    file.reset();
    movie = {};
    std::vector<uint8_t>().swap(input);
    std::vector<uint8_t>().swap(expanded);
    std::vector<uint8_t>().swap(encoded);
}

void Player::stop() {
    release_movie();
    state = State::closed;
    message = "";
    area = output = video_rect = {};
    muted = false;
    presented = decoded = finish_at = clock_start = offset = frame_pts = last_pts = 0;
    avi_frame = decode_us = dropped = shown_pts = play_started = last_report = jpeg_time = 0;
    surface_slots = 3;
    full_surface = true;
    overlay_top = 0;
    overlay_bottom = UINT16_MAX;
    queued = input_end = video_end = picture = staged = false;
    asynchronous = poll_frame = ordered = true;
    async_confirmed = resize_frame = indexing = seek_paused = timeline = false;
    audio_start = 0;
}

void Player::fail(const char* reason, int status) {
    char line[180];
    std::snprintf(line, sizeof(line), "LOCAL_VIDEO error=%d %s", status, reason);
    pxa_log_write(PXA_LOG_LEVEL_WARN, line);
    release_movie();
    state = State::failed;
    message = reason;
}

uint64_t Player::position() const {
    if (!clock_start) return offset;
    const auto elapsed = now_us() - clock_start;
    return offset + (audio_clock ? std::min<uint64_t>(elapsed, 150000) : elapsed);
}
void Player::toggle() {
    if (state == State::playing) {
        offset = position();
        clock_start = 0;
        stop_audio();
        state = State::paused;
    } else if (state == State::paused) {
        seek(offset, false);
    }
}
void Player::suspend() {
    if (state == State::playing) toggle();
    else if (state == State::seeking) seek_paused = true;
}

bool Player::can_seek() const {
    return decoder && movie.duration && (state == State::playing || state == State::paused ||
           state == State::seeking || state == State::ended);
}
void Player::seek(uint64_t target, bool stay_paused) {
    if (!can_seek()) return;
    stop_audio();
    const auto status = pxa_io(decoder, PXA_VIDEO_IO_RESET, nullptr, 0);
    if (status) return fail("无法重置视频解码器", status);
    queued = input_end = video_end = picture = staged = timeline = resize_frame = false;
    clock_start = finish_at = 0;
    offset = std::min(target, movie.duration);
    seek_paused = stay_paused;
    indexing = true;
    state = State::seeking;
    message = "正在定位";
    movie.begin_seek(offset);
}

void Player::pump_seek() {
    const auto started = now_us();
    do {
        const auto result = movie.seek_step(file);
        if (result == Result::retry) continue;
        if (result != Result::ok) return fail("无法定位到选定时间");
        audio_start = offset = movie.seek_time();
        avi_frame = movie.seek_frame();
        indexing = false;
        load_parameters();
        return;
    } while (now_us() - started < 5500);
}

bool Player::load_parameters() {
    if (movie.video.parameters.empty()) return true;
    input.assign(16, 0);
    input.insert(input.end(), movie.video.parameters.begin(), movie.video.parameters.end());
    const auto status = pxa_video_decode(decoder, input.data(), input.size(), 0, 0);
    if (status) fail("设备不支持此 H.264 码流", status);
    return !status;
}

void Player::set_area(Area new_area) {
    if (area == new_area) return;
    area = new_area;
    if (!decoder) return;
    cancel(surface_request);
    cancel(layer_request);
    if (surface) {
        pxa_video_bind_surface(decoder, 0, 0, 0, 0, 0);
        close(surface);
    }
    staged = false;
    if (queued) picture = false;
    resize_frame = !queued && decoded > 0;
    create_surface();
}

void Player::create_surface() {
    if (!area.w || !area.h) return;
    const auto w = movie.video.width, h = movie.video.height;
    // Fit the video inside the physical-pixel rectangle reserved by the UI.
    uint32_t out_w = std::min<uint32_t>(area.w, 960);
    uint32_t out_h = std::min<uint32_t>(area.h, 960);
    if (uint64_t(out_w) * h > uint64_t(out_h) * w)
        out_w = std::max(1u, out_h * w / h);
    else
        out_h = std::max(1u, out_w * h / w);
    uint16_t native_w = out_w, native_h = out_h;
    const unsigned near_fit = movie.video.codec == Codec::mjpeg ? 93 : 97;
    if (!pxa_video_preferred_size(decoder, &native_w, &native_h) &&
        native_w * 100u >= out_w * near_fit && native_h * 100u >= out_h * near_fit) {
        out_w = native_w;
        out_h = native_h;
    }
    const auto pixels = uint64_t(area.w) * area.h;
    const bool cover = full_surface && pixels <= 854u * 480u &&
        (out_w * out_h * 4 >= pixels * 3 || pixels <= 320u * 320u);
    const uint16_t left = (area.w - out_w) / 2, top = (area.h - out_h) / 2;
    output = cover ? area : Area{uint16_t(area.x + left), uint16_t(area.y + top),
                                 uint16_t(out_w), uint16_t(out_h)};
    video_rect = {uint16_t(cover ? left : 0), uint16_t(cover ? top : 0),
                  uint16_t(out_w), uint16_t(out_h)};
    uint8_t packet[64];
    uint32_t bytes;
    const uint8_t flags = PXA_SURFACE_HOST_PRODUCED | (cover ? PXA_SURFACE_PREFER_DIRECT_SCANOUT : 0);
    const pxa_surface_desc_t desc{output.w, output.h, PXA_SURFACE_RGB565, surface_slots, flags};
    surface_request = token();
    if (!pxa_surface_build_create(packet, sizeof(packet), surface_request, desc, &bytes) ||
        pxa_control_packet(packet, bytes)) fail("无法创建视频画面");
}

void Player::set_overlay(uint16_t top, uint16_t bottom) {
    if (overlay_top == top && overlay_bottom == bottom) return;
    overlay_top = top;
    overlay_bottom = bottom;
    apply_overlay();
}

void Player::apply_overlay() {
    if (!surface) return;
    pxa_surface_rect_t regions[2]{};
    uint8_t count = 0;
    const int top = std::clamp(int(overlay_top) - output.y, 0, int(output.h));
    const int bottom = std::clamp(int(overlay_bottom) - output.y, top, int(output.h));
    if (top) regions[count++] = {0, 0, output.w, uint16_t(top)};
    if (bottom < output.h)
        regions[count++] = {0, uint16_t(bottom), output.w, uint16_t(output.h - bottom)};
    uint8_t packet[64];
    uint32_t bytes;
    if (pxa_surface_build_opaque_ui_regions(packet, sizeof(packet), token(), surface, regions, count, &bytes))
        pxa_control_packet(packet, bytes);
}

static uint32_t audio_rate(const Track& track) {
    constexpr uint32_t rates[] = {96000, 88200, 64000, 48000, 44100, 32000, 24000,
                                  22050, 16000, 12000, 11025, 8000, 7350};
    return track.codec == Codec::aac ? rates[track.aac_rate] : track.scale;
}
void Player::setup_audio() {
    if (movie.audio.codec == Codec::none || muted) {
        state = State::playing;
        if (timeline) clock_start = now_us();
        return;
    }
    if (audio_permission) {
        open_audio();
    } else {
        permission_request = token();
        const auto status = acquire(permission_request, "audio.playback", "media");
        if (status) mute(status);
    }
}
void Player::open_audio() {
    audio_request = token();
    auto status = pxa_audio_open_pcm_buffered(audio_request, audio_permission,
                  audio_rate(movie.audio), movie.audio.channels);
    if (status) mute(status);
}
void Player::stop_audio() {
    cancel(permission_request);
    cancel(audio_request);
    cancel(gain_request);
    cancel(audio_query);
    close(audio);
    audio_clock = audio_has_base = audio_finishing = audio_end = false;
    next_audio_query = audio_base = audio_bytes = 0;
    audio_sample = {};
    encoded.clear();
}
void Player::mute(int status) {
    offset = position();
    stop_audio();
    muted = true;
    if (state == State::opening) state = State::playing;
    if (timeline && state == State::playing) clock_start = now_us();
    char line[72];
    std::snprintf(line, sizeof(line), "LOCAL_VIDEO audio unavailable=%d", status);
    pxa_log_write(PXA_LOG_LEVEL_INFO, line);
}

void Player::pump_audio() {
    if (!audio || !timeline || state != State::playing) return;
    const auto rate = audio_rate(movie.audio);
    const unsigned stride = movie.audio.channels * 2;
    const auto current = position();
    const auto now = now_us();
    if (audio_has_base && !audio_query && now >= next_audio_query) {
        audio_query = token();
        if (pxa_audio_query(audio_query, audio)) audio_query = 0;
        next_audio_query = now + 100000;
    }
    const uint64_t ahead = current + (audio_has_base ? 220000 : 9000);
    for (unsigned budget = 0; budget < 8; ++budget) {
        if (!audio_sample.size && !audio_end) {
            const auto r = movie.next_audio(file, audio_sample);
            if (r == Result::retry) return;
            if (r != Result::ok && r != Result::end) return mute(PXA_STATUS_IO_ERROR);
            audio_end = r == Result::end;
            audio_bytes = 0;
            if (r == Result::ok) {
                const auto start = movie.audio.time(audio_sample.pts);
                if (movie.audio.codec == Codec::pcm && start < audio_start) {
                    const auto skip = std::min<uint64_t>(audio_sample.size / stride,
                                          ((audio_start - start) * rate + 999999) / 1000000);
                    audio_bytes = uint32_t(skip * stride);
                }
                if (audio_sample.pts < movie.audio.edit_start || audio_bytes == audio_sample.size ||
                    (movie.audio.codec == Codec::aac && start < audio_start)) {
                    audio_sample = {};
                    continue;
                }
            }
        }
        if (audio_end) {
            if (movie.audio.codec == Codec::aac && !audio_finishing) {
                const auto status = pxa_audio_finish_encoded(audio);
                if (status) return mute(status);
                audio_finishing = true;
            }
            return;
        }
        const uint64_t pts = movie.audio.time(audio_sample.pts) + uint64_t(audio_bytes / stride) * 1000000 / rate;
        if (pts > ahead) return;
        if (movie.audio.codec == Codec::pcm) {
            const auto bytes = std::min(audio_sample.size - audio_bytes, rate / 50 * stride);
            if (file.read(audio_sample.offset + audio_bytes, pcm.data(), bytes) != Result::ok)
                return mute(PXA_STATUS_IO_ERROR);
            const auto result = pxa_audio_write_pcm(audio, pcm.data(), bytes);
            if (result == PXA_STATUS_WOULD_BLOCK) return;
            if (result != int32_t(bytes)) return mute(result);
            audio_bytes += bytes;
            if (audio_bytes == audio_sample.size) audio_sample = {};
        } else {
            constexpr size_t audio_header = 14, adts_header = 7;
            constexpr size_t prefix = PXA_FS_READ_AT_HEADER_BYTES - audio_header - adts_header;
            if (encoded.empty()) {
                if (audio_sample.size > PXA_AUDIO_ENCODED_PACKET_BYTES - adts_header)
                    return mute(PXA_STATUS_LIMIT_EXCEEDED);
                const unsigned bytes = audio_sample.size + adts_header;
                encoded.resize(prefix + audio_header + bytes);
                // AAC packets are much smaller than a metadata cache page.
                // Read just the packet, then reuse it if the writer is full.
                if (file.read_packet(audio_sample.offset, encoded.data(), audio_sample.size) != Result::ok)
                    return mute(PXA_STATUS_IO_ERROR);
                auto* packet = encoded.data() + prefix;
                auto* adts = packet + audio_header;
                pxa_store_u16(packet, 1);
                pxa_store_u16(packet + 2, 0);
                pxa_store_u64(packet + 4, pts);
                pxa_store_u16(packet + 12, bytes);
                const auto channels = movie.audio.channels;
                adts[0] = 0xff;
                adts[1] = 0xf1;
                adts[2] = (1 << 6) | (movie.audio.aac_rate << 2) | (channels >> 2);
                adts[3] = ((channels & 3) << 6) | (bytes >> 11);
                adts[4] = bytes >> 3;
                adts[5] = ((bytes & 7) << 5) | 31;
                adts[6] = 0xfc;
            }
            const auto result = pxa_audio_write_encoded(audio, encoded.data() + prefix, encoded.size() - prefix);
            if (result == PXA_STATUS_WOULD_BLOCK) return;
            if (result != int32_t(encoded.size() - prefix)) return mute(result);
            encoded.clear();
            audio_sample = {};
        }
        if (!audio_has_base) {
            audio_base = pts;
            audio_has_base = true;
            audio_query = token();
            if (pxa_audio_query(audio_query, audio)) audio_query = 0;
            next_audio_query = now + 25000;
            return;
        }
    }
}

void Player::accept(const pxa_video_frame_t& frame) {
    if (!frame.frame_bytes) {
        if (input_end) video_end = true;
        return;
    }
    if (frame.width != movie.video.width || frame.height != movie.video.height)
        return fail("视频中途改变了分辨率");
    ++decoded;
    decode_us += frame.decode_us;
    if (movie.video.codec == Codec::mjpeg)
        jpeg_time = jpeg_time ? (jpeg_time * 3 + frame.decode_us) / 4 : frame.decode_us;
    if (frame.pts_us < movie.video.edit_start) return;
    frame_pts = movie.avi && movie.video.codec == Codec::h264 ? movie.avi_pts(avi_frame++) :
                movie.video.time(frame.pts_us);
    if (state == State::seeking && frame_pts < offset) return;
    last_pts = frame_pts;
    if (state == State::playing && timeline && position() > frame_pts + 90000 &&
        (movie.video.codec != Codec::mjpeg || frame_pts < shown_pts + 180000)) {
        ++dropped;
        return;
    }
    picture = true;
}

void Player::submit(uint8_t* bytes, size_t size, uint64_t pts) {
    int status = PXA_STATUS_UNSUPPORTED;
    if (asynchronous) {
        status = pxa_video_queue_decode(decoder, bytes, size, pts, input_end);
        if (status == PXA_STATUS_UNSUPPORTED) asynchronous = false;
    }
    if (asynchronous) {
        if (status) return fail("视频解码失败", status);
        queued = async_confirmed = true;
        return;
    }
    status = pxa_video_decode(decoder, bytes, size, pts, input_end);
    if (status) return fail("视频解码失败", status);
    pxa_video_frame_t frame{};
    status = pxa_video_frame_info(decoder, &frame);
    if (status && status != PXA_STATUS_WOULD_BLOCK) return fail("无法读取解码画面", status);
    accept(frame);
}

void Player::pump_video() {
    if (!decoder || !surface || layer_request) return;
    if (resize_frame) {
        // The decoder still owns the last frame until the next access unit.
        pxa_video_frame_t frame{};
        if (!pxa_video_frame_info(decoder, &frame)) picture = true;
        resize_frame = false;
    }
    const bool running = state == State::playing || state == State::seeking;
    if (!running && !picture) return;
    if (!picture && !queued && running && !video_end) decode_next();
    if (!decoder) return;
    if (queued && !picture) {
        pxa_video_frame_t frame{};
        int status = poll_frame ? pxa_video_poll_frame(decoder, &frame) : PXA_STATUS_UNSUPPORTED;
        if (status == PXA_STATUS_UNSUPPORTED) {
            poll_frame = false;
            status = pxa_video_poll_decode(decoder);
            if (!status) {
                status = pxa_video_frame_info(decoder, &frame);
                if (status == PXA_STATUS_WOULD_BLOCK) status = 0;
            }
        }
        if (status == PXA_STATUS_WOULD_BLOCK) return;
        if (status) return fail("视频解码失败", status);
        queued = false;
        accept(frame);
    }
    if (picture) {
        if (!staged) {
            const auto status = pxa_video_prepare_surface(decoder);
            if (status == PXA_STATUS_WOULD_BLOCK) return;
            if (status) return fail("无法准备视频画面", status);
            staged = true;
        }
        if (state == State::playing && timeline && position() + 7000 < frame_pts) {
            // Read ahead while this picture is early. Once it is due, submit
            // it before issuing another potentially blocking SD read.
            if (async_confirmed && !queued && !video_end) decode_next();
            if (!decoder || position() + 7000 < frame_pts) return;
        }
        int status = ordered ? pxa_video_present_surface_ordered(decoder, presented + 1) : PXA_STATUS_UNSUPPORTED;
        if (status == PXA_STATUS_UNSUPPORTED) {
            ordered = false;
            status = pxa_video_present_surface(decoder, presented + 1);
        }
        if (status == PXA_STATUS_WOULD_BLOCK) return;
        if (status) return fail("无法显示视频画面", status);
        picture = staged = false;
        ++presented;
        shown_pts = frame_pts;
        if (!timeline && running) {
            timeline = true;
            if (!play_started) play_started = now_us();
            if (state == State::seeking) {
                report("seek");
                if (seek_paused) state = State::paused;
                else {
                    state = State::opening;
                    setup_audio();
                }
                return;
            }
            clock_start = now_us();
        }
    }
    if (state == State::seeking && video_end) return fail("选定位置没有可显示的画面");
    if (state != State::playing) return;
    if (timeline && now_us() - last_report >= 5000000) report("progress");
    if (video_end) {
        if (!presented) return fail("视频中没有可显示的画面");
        if (!finish_at) finish_at = std::clamp(movie.duration, last_pts, last_pts + 250000);
        if (position() < finish_at) return;
        stop_audio();
        offset = finish_at;
        clock_start = 0;
        state = State::ended;
        report("ended");
        return;
    }
    if (async_confirmed && !picture && !queued) decode_next();
}

void Player::decode_next() {
    Sample sample;
    auto result = input_end ? Result::end : movie.next(file, sample);
    // JPEG pictures are independently decodable. Skip stale packets before
    // spending SD bandwidth and CPU time on them when the audio clock leads.
    if (state == State::playing && timeline && movie.video.codec == Codec::mjpeg) {
        const auto now = position() + std::min<uint64_t>(jpeg_time, 220000);
        for (unsigned i = 0; result == Result::ok && i < 24 &&
            now > movie.video.time(sample.pts) + 45000; ++i) {
            ++dropped;
            result = movie.next(file, sample);
        }
    }
    if (result == Result::retry) return;
    if (result == Result::end) {
        input_end = true;
        uint8_t drain[16]{};
        submit(drain, sizeof(drain), 0);
        return;
    }
    if (result != Result::ok) return fail(result == Result::io ? "读取失败，请检查 SD 卡" : "视频数据不完整");
    if (sample.size > packet_limit) return fail("单帧大小超过设备限制");
    if (movie.video.codec == Codec::mjpeg) {
        constexpr size_t header = PXA_FS_READ_AT_HEADER_BYTES;
        constexpr size_t alignment = 128;
        static_assert(header >= 16);
        input.resize(header + alignment - 1 + sample.size);
        // FatFs skips the first partial sector before sending full sectors to
        // DMA. Match the destination and file offset modulo the cache line.
        const auto shift = (sample.offset - uintptr_t(input.data() + header)) & (alignment - 1);
        auto* packet = input.data() + shift;
        if (file.read_packet(sample.offset, packet, sample.size) != Result::ok)
            return fail("读取失败，请检查 SD 卡");
        submit(packet + header - 16, sample.size + 16, sample.pts);
        return;
    }
    input.resize(size_t(sample.size) + 16);
    if (file.read(sample.offset, input.data() + 16, sample.size) != Result::ok)
        return fail("读取失败，请检查 SD 卡");
    auto* packet = &input;
    if (movie.video.codec == Codec::h264) {
        const auto length = movie.video.nal_length;
        if (!frame_avc(input, length, expanded, packet_limit)) return fail("H.264 视频帧格式不受支持");
        if (length && length != 4) packet = &expanded;
    }
    submit(packet->data(), packet->size(), sample.pts);
}

void Player::report(const char* action) {
    last_report = now_us();
    char line[222];
    std::snprintf(line, sizeof(line),
        "LOCAL_VIDEO %s media_ms=%llu frame_ms=%llu frames=%llu decoded=%llu dropped=%llu elapsed_ms=%llu decode_ms=%llu audio_clock=%d",
        action, (unsigned long long)(position() / 1000), (unsigned long long)(shown_pts / 1000),
        (unsigned long long)presented, (unsigned long long)decoded, (unsigned long long)dropped,
        (unsigned long long)(play_started ? (last_report - play_started) / 1000 : 0),
        (unsigned long long)(decode_us / 1000), audio_clock);
    pxa_log_write(PXA_LOG_LEVEL_INFO, line);
}

void Player::tick() {
    if (state == State::seeking && indexing) {
        pump_seek();
    } else if (state == State::playing || state == State::paused ||
               state == State::seeking || state == State::ended) {
        pump_audio();
        pump_video();
        pump_audio();
    }
}

bool Player::event(const pxa_event_t& e) {
    pxa_video_capability_t cap{};
    if (pxa_video_parse_capability(&e, cap_request, &cap)) {
        cap_request = 0;
        if (!cap.status && cap.codec > 0 && cap.codec < std::size(caps) &&
            (!caps[cap.codec].count || cap.implementation == PXA_VIDEO_HARDWARE)) caps[cap.codec] = cap;
        if (!cap.status && cap.index + 1 < cap.count) {
            cap_request = token();
            if (pxa_video_request_capability(cap_request, cap.index + 1)) cap_request = 0;
        }
        if (!cap_request) {
            cap_ready = true;
            if (state == State::opening && !decoder_request && !decoder) open_decoder();
        }
        return true;
    }
    if (e.service == PXA_VIDEO_SERVICE && e.opcode == PXA_VIDEO_OPEN && e.payload_size >= 4) {
        const int status = int32_t(pxa_load_u32(e.payload));
        uint64_t handle = !status && e.payload_size == 12 ? pxa_load_u64(e.payload + 4) : 0;
        if (e.token != decoder_request) {
            close(handle);
            return true;
        }
        decoder_request = 0;
        if (!handle) {
            fail("设备无法解码此视频", status);
            return true;
        }
        decoder = handle;
        if (load_parameters()) create_surface();
        return true;
    }
    pxa_surface_create_result_t sr{};
    if (pxa_surface_parse_create(&e, e.token, &sr)) {
        if (e.token != surface_request) {
            close(sr.handle);
            return true;
        }
        surface_request = 0;
        if (sr.status) {
            if (surface_slots == 3 && sr.status == PXA_STATUS_RESOURCE_LIMIT) {
                surface_slots = 2;
                create_surface();
            } else if (full_surface && output == area && sr.status == PXA_STATUS_RESOURCE_LIMIT &&
                       (video_rect.w != output.w || video_rect.h != output.h)) {
                full_surface = false;
                create_surface();
            } else fail("设备无法分配视频画面", sr.status);
            return true;
        }
        surface = sr.handle;
        const auto bound = pxa_video_bind_surface(decoder, surface,
            video_rect.x, video_rect.y, video_rect.w, video_rect.h);
        uint8_t packet[64];
        uint32_t bytes;
        layer_request = token();
        if (bound || !pxa_surface_build_configure_layer(packet, sizeof(packet), layer_request,
                     surface, output.x, output.y, output.w, output.h, 0, 1, &bytes) ||
            pxa_control_packet(packet, bytes)) fail("无法配置视频画面", bound);
        return true;
    }
    if (layer_request && e.token == layer_request && e.service == PXA_SURFACE_SERVICE &&
        e.opcode == PXA_SURFACE_CONFIGURE_LAYER && e.payload_size == 4) {
        layer_request = 0;
        auto status = int32_t(pxa_load_u32(e.payload));
        if (status) fail("无法布局视频画面", status);
        else {
            apply_overlay();
            if (state == State::opening && !permission_request && !audio_request && !gain_request) setup_audio();
        }
        return true;
    }
    pxa_permission_acquire_result_t permission{};
    if (pxa_permission_parse_acquire(&e, permission_request, &permission)) {
        permission_request = 0;
        if (permission.status) mute(permission.status);
        else {
            audio_permission = permission.handle;
            open_audio();
        }
        return true;
    }
    pxa_permission_revoked_t revoked{};
    if (pxa_permission_parse_revoked(&e, &revoked) && revoked.name_size == 14 &&
        !std::memcmp(revoked.name, "audio.playback", 14)) {
        close(audio_permission);
        if (audio || permission_request || audio_request) mute(PXA_STATUS_DENIED);
        return true;
    }
    pxa_audio_pcm_result_t pcm_result{};
    if (pxa_audio_parse_pcm_buffered(&e, e.token, &pcm_result)) {
        if (e.token != audio_request) {
            close(pcm_result.source.handle);
            return true;
        }
        audio_request = 0;
        if (pcm_result.source.status) {
            mute(pcm_result.source.status);
            return true;
        }
        audio = pcm_result.source.handle;
        gain_request = token();
        auto status = pxa_audio_commit_gain(gain_request, audio, 0);
        if (status) mute(status);
        return true;
    }
    int32_t status;
    if (pxa_audio_parse_status(&e, gain_request, PXA_AUDIO_COMMIT_GRAPH, &status)) {
        gain_request = 0;
        if (!status && movie.audio.codec == Codec::aac)
            status = pxa_audio_configure_encoded(audio, PXA_AUDIO_ENCODED_AAC_ADTS);
        if (status) mute(status);
        else {
            state = State::playing;
            if (timeline) clock_start = now_us();
        }
        return true;
    }
    pxa_audio_state_result_t audio_state{};
    if (pxa_audio_parse_state(&e, audio_query, &audio_state)) {
        audio_query = 0;
        if (audio_state.status) mute(audio_state.status);
        else if (state == State::playing && audio_has_base && audio_state.accepted_samples) {
            offset = audio_base + audio_state.accepted_samples * 1000000 / audio_rate(movie.audio);
            clock_start = now_us();
            audio_clock = true;
            if (audio_end && !audio_state.queued_samples) {
                uint32_t flags = 0;
                if (movie.audio.codec == Codec::pcm || (audio_finishing &&
                    !pxa_audio_encoded_state(audio, &flags) && (flags & PXA_AUDIO_ENCODED_DRAINED)))
                    stop_audio();
            }
        }
        return true;
    }
    return false;
}
}
