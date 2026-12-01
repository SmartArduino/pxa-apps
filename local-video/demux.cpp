// SPDX-License-Identifier: MIT
#include "demux.hpp"
#include <algorithm>
#include <cstring>
#include <limits>

namespace local_video {
namespace {
uint16_t be16(const uint8_t* b) { return uint16_t(b[0] << 8 | b[1]); }
uint32_t be32(const uint8_t* b) { return uint32_t(be16(b)) << 16 | be16(b + 2); }
uint64_t be64(const uint8_t* b) { return uint64_t(be32(b)) << 32 | be32(b + 4); }
uint16_t le16(const uint8_t* b) { return uint16_t(b[1] << 8 | b[0]); }
uint32_t le32(const uint8_t* b) { return uint32_t(le16(b + 2)) << 16 | le16(b); }

uint64_t to_us(uint64_t ticks, uint32_t scale) {
    const uint64_t seconds = ticks / scale;
    if (seconds > (UINT64_MAX - 1000000) / 1000000) return UINT64_MAX;
    return seconds * 1000000 + ticks % scale * 1000000 / scale;
}

Result read_box(Reader& f, Box parent, uint64_t offset, uint8_t* out, size_t n) {
    if (offset > parent.size() || n > parent.size() - offset) return Result::invalid;
    return f.read(parent.data + offset, out, n);
}

Result box_at(Reader& f, uint64_t at, uint64_t limit, Box& box) {
    uint8_t b[16];
    if (at == limit) return Result::end;
    if (at > limit || limit - at < 8) return Result::invalid;
    auto r = f.read(at, b, 8);
    if (r != Result::ok) return r;
    uint64_t n = be32(b), header = 8;
    if (n == 1) {
        if (limit - at < 16) return Result::invalid;
        r = f.read(at + 8, b + 8, 8);
        if (r != Result::ok) return r;
        n = be64(b + 8);
        header = 16;
    } else if (!n) {
        n = limit - at;
    }
    if (n < header || n > limit - at) return Result::invalid;
    box = {at + header, at + n, be32(b + 4)};
    return Result::ok;
}

Result child(Reader& f, Box parent, uint32_t type, Box& result) {
    for (uint64_t at = parent.data; at < parent.end;) {
        auto r = box_at(f, at, parent.end, result);
        if (r != Result::ok || result.type == type) return r;
        at = result.end;
    }
    result = {};
    return Result::end;
}

bool avcc(const uint8_t* b, size_t n, Track& t) {
    if (n < 7 || b[0] != 1) return false;
    t.nal_length = (b[4] & 3) + 1;
    size_t at = 6;
    auto sets = [&](unsigned count) {
        while (count--) {
            if (n - at < 2) return false;
            const size_t length = be16(b + at);
            at += 2;
            if (!length || length > n - at || t.parameters.size() + length + 4 > 4096) return false;
            t.parameters.insert(t.parameters.end(), {0, 0, 0, 1});
            t.parameters.insert(t.parameters.end(), b + at, b + at + length);
            at += length;
        }
        return true;
    };
    if (!sets(b[5] & 31) || at == n) return false;
    return sets(b[at++]);
}

Result table(Reader& f, Box stbl, uint32_t type, uint32_t row_size, Box& out, uint32_t& count) {
    auto r = child(f, stbl, type, out);
    if (r != Result::ok) return r;
    uint8_t b[8];
    r = read_box(f, out, 0, b, sizeof(b));
    if (r != Result::ok) return r;
    count = be32(b + 4);
    return count && count <= (out.size() - 8) / row_size ? Result::ok : Result::invalid;
}

// MPEG-4 sample entries may identify the codec through an elementary stream
// descriptor instead of the entry's four-character code.
struct EsDescriptor {
    uint8_t bytes[512];
    size_t at = 4, end = 0;
    uint8_t object_type = 0;
    bool read(uint8_t id) {
        if (at == end || bytes[at++] != id) return false;
        size_t length = 0;
        for (unsigned i = 0; i < 4 && at < end; ++i) {
            const uint8_t byte = bytes[at++];
            length = (length << 7) | (byte & 127);
            if (!(byte & 128)) {
                if (length > end - at) return false;
                end = at + length;
                return true;
            }
        }
        return false;
    }
};

Result decoder_config(Reader& f, Box entry, EsDescriptor& es) {
    Box box;
    auto r = child(f, entry, tag("esds"), box);
    if (r != Result::ok) return r;
    if (box.size() < es.at || box.size() > sizeof(es.bytes)) return Result::unsupported;
    es.end = size_t(box.size());
    r = read_box(f, box, 0, es.bytes, es.end);
    if (r != Result::ok) return r;
    if (!es.read(3) || es.end - es.at < 3 || (es.bytes[es.at + 2] & 0xe0))
        return Result::unsupported;
    es.at += 3;
    if (!es.read(4) || es.end - es.at < 13) return Result::unsupported;
    es.object_type = es.bytes[es.at];
    es.at += 13;
    return Result::ok;
}

Result description(Reader& f, Box stbl, bool video, Track& t) {
    Box stsd, entry;
    uint8_t b[28];
    auto r = child(f, stbl, tag("stsd"), stsd);
    if (r != Result::ok) return r;
    r = read_box(f, stsd, 0, b, 8);
    if (r != Result::ok) return r;
    if (be32(b + 4) != 1) return Result::unsupported;
    r = box_at(f, stsd.data + 8, stsd.end, entry);
    if (r != Result::ok) return r;
    if (video) {
        if (entry.size() < 78) return Result::invalid;
        if (entry.type == tag("avc1") || entry.type == tag("avc3")) t.codec = Codec::h264;
        else if (entry.type == tag("jpeg") || entry.type == tag("mjpa") ||
                 entry.type == tag("mjpg") || entry.type == tag("MJPG")) t.codec = Codec::mjpeg;
        else if (entry.type == tag("mp4v")) {
            EsDescriptor es;
            r = decoder_config(f, {entry.data + 78, entry.end, entry.type}, es);
            if (r != Result::ok) return r;
            if (es.object_type != 0x6c) return Result::unsupported;
            t.codec = Codec::mjpeg;
        }
        else return Result::unsupported;
        r = read_box(f, entry, 24, b, 4);
        if (r != Result::ok) return r;
        t.width = be16(b);
        t.height = be16(b + 2);
        if (!t.width || !t.height) return Result::invalid;
        if (t.codec == Codec::mjpeg) return Result::ok;
        entry.data += 78;
        Box config;
        r = child(f, entry, tag("avcC"), config);
        if (r != Result::ok) return r;
        if (config.size() > 4096) return Result::unsupported;
        std::vector<uint8_t> raw(size_t(config.size()));
        r = read_box(f, config, 0, raw.data(), raw.size());
        if (r != Result::ok) return r;
        if (!avcc(raw.data(), raw.size(), t)) return Result::invalid;
        return !t.parameters.empty() || entry.type == tag("avc3") ? Result::ok : Result::invalid;
    }
    // Read the AudioSpecificConfig from the MPEG-4 elementary stream descriptor.
    if (entry.type != tag("mp4a")) return Result::unsupported;
    r = read_box(f, entry, 0, b, sizeof(b));
    if (r != Result::ok) return r;
    if (be16(b + 8) != 0) return Result::unsupported;
    entry.data += 28;
    EsDescriptor es;
    r = decoder_config(f, entry, es);
    if (r != Result::ok) return r;
    if (es.object_type != 0x40 || !es.read(5) || es.end - es.at < 2 ||
        es.bytes[es.at] >> 3 != 2) return Result::unsupported;
    t.aac_rate = ((es.bytes[es.at] & 7) << 1) | (es.bytes[es.at + 1] >> 7);
    t.channels = (es.bytes[es.at + 1] >> 3) & 15;
    if (t.aac_rate > 12 || t.channels < 1 || t.channels > 2) return Result::unsupported;
    t.codec = Codec::aac;
    return Result::ok;
}

Result read_edits(Reader& f, Box track, uint32_t movie_scale, Track& t) {
    Box edts, elst;
    auto r = child(f, track, tag("edts"), edts);
    if (r == Result::end) return Result::ok;
    if (r != Result::ok) return r;
    r = child(f, edts, tag("elst"), elst);
    if (r == Result::end) return Result::ok;
    if (r != Result::ok) return r;
    uint8_t b[20];
    if ((r = read_box(f, elst, 0, b, 8)) != Result::ok) return r;
    const auto count = be32(b + 4);
    if (b[0] > 1 || !count || count > 2 || !movie_scale) return Result::ok;
    const unsigned width = b[0] ? 8 : 4;
    const unsigned stride = width * 2 + 4;
    uint64_t delay = 0;
    for (unsigned i = 0; i < count; ++i) {
        if ((r = read_box(f, elst, 8 + i * stride, b, stride)) != Result::ok) return r;
        const auto length = width == 8 ? be64(b) : be32(b);
        const auto start = width == 8 ? be64(b + width) : be32(b + width);
        if (be32(b + width * 2) != 0x10000) return Result::ok;
        if (start == (width == 8 ? UINT64_MAX : UINT32_MAX)) {
            if (i || count != 2) return Result::ok;
            delay = to_us(length, movie_scale);
        } else if (i + 1 == count && !(b[width] & 0x80)) {
            const auto duration = to_us(length, movie_scale);
            if (duration > UINT64_MAX - delay) return Result::invalid;
            t.edit_start = to_us(start, t.scale);
            t.edit_delay = delay;
            if (duration) t.duration = delay + duration;
        } else return Result::ok;
    }
    return Result::ok;
}

Result mp4_track(Reader& f, Box track, Box mdia, uint32_t movie_scale, bool video, Track& t) {
    Box header, minf, stbl;
    auto r = child(f, mdia, tag("mdhd"), header);
    if (r != Result::ok) return r;
    uint8_t b[32];
    r = read_box(f, header, 0, b, 20);
    if (r != Result::ok) return r;
    if (b[0] == 1) {
        r = read_box(f, header, 20, b + 20, 12);
        if (r != Result::ok) return r;
        t.scale = be32(b + 20);
        t.duration = be64(b + 24);
    } else if (!b[0]) {
        t.scale = be32(b + 12);
        t.duration = be32(b + 16);
    } else return Result::unsupported;
    if (!t.scale) return Result::invalid;
    t.duration = to_us(t.duration, t.scale);
    if ((r = read_edits(f, track, movie_scale, t)) != Result::ok) return r;
    if ((r = child(f, mdia, tag("minf"), minf)) != Result::ok ||
        (r = child(f, minf, tag("stbl"), stbl)) != Result::ok ||
        (r = description(f, stbl, video, t)) != Result::ok ||
        (r = child(f, stbl, tag("stsz"), t.sizes)) != Result::ok ||
        (r = read_box(f, t.sizes, 0, b, 12)) != Result::ok) return r;
    t.fixed_size = be32(b + 4);
    t.count = be32(b + 8);
    if (!t.count) return Result::unsupported;
    if (!t.fixed_size && t.count > (t.sizes.size() - 12) / 4) return Result::invalid;
    r = table(f, stbl, tag("stco"), 4, t.chunks, t.chunk_count);
    if (r == Result::end) {
        t.wide_offsets = true;
        r = table(f, stbl, tag("co64"), 8, t.chunks, t.chunk_count);
    }
    if (r != Result::ok ||
        (r = table(f, stbl, tag("stsc"), 12, t.mappings, t.map_count)) != Result::ok ||
        (r = table(f, stbl, tag("stts"), 8, t.timing, t.time_count)) != Result::ok) return r;
    if (t.codec == Codec::h264) {
        r = table(f, stbl, tag("stss"), 4, t.sync, t.sync_count);
        if (r != Result::ok && r != Result::end) return r;
    }
    r = table(f, stbl, tag("ctts"), 8, t.composition, t.composition_count);
    if (r == Result::end) return Result::ok;
    if (r != Result::ok || (r = read_box(f, t.composition, 0, b, 1)) != Result::ok) return r;
    if (b[0] > 1) return Result::unsupported;
    t.signed_cts = b[0] == 1;
    return Result::ok;
}

Result riff_chunk(Reader& f, uint64_t at, uint64_t limit, Box& box, uint64_t& next) {
    uint8_t b[8];
    if (at == limit) return Result::end;
    if (at > limit || limit - at < 8) return Result::invalid;
    auto r = f.read(at, b, sizeof(b));
    if (r != Result::ok) return r;
    const uint64_t n = le32(b + 4);
    if (n + (n & 1) > limit - at - 8) return Result::invalid;
    box = {at + 8, at + 8 + n, be32(b)};
    next = box.end + (n & 1);
    return Result::ok;
}

Result riff_list(Reader& f, Box& list, uint32_t& type) {
    uint8_t b[4];
    auto r = read_box(f, list, 0, b, sizeof(b));
    if (r != Result::ok) return r;
    type = be32(b);
    list.data += 4;
    return Result::ok;
}

Codec avi_codec(uint32_t code) {
    switch (code) {
    case tag("MJPG"): case tag("mjpg"): case tag("JPEG"): case tag("jpeg"):
        return Codec::mjpeg;
    case tag("H264"): case tag("h264"): case tag("X264"): case tag("x264"):
    case tag("AVC1"): case tag("avc1"): case tag("DAVC"):
        return Codec::h264;
    default: return Codec::none;
    }
}
}

Result Track::next(Reader& f, Sample& sample) {
    auto& [index, chunk, mapping, in_chunk, time_run, time_left, delta, cts_run,
           cts_left, sync_run, next_sync, cts, dts, offset] = cursor;
    if (index == count) return Result::end;
    uint8_t b[12];
    Result r;
    if (!in_chunk) {
        if (chunk == chunk_count) return Result::invalid;
        ++chunk;
        const auto map_offset = uint64_t(mapping) * 12 + 8;
        r = read_box(f, mappings, map_offset, b, 12);
        if (r != Result::ok) return r;
        if (mapping + 1 < map_count) {
            uint8_t next[4];
            r = read_box(f, mappings, map_offset + 12, next, 4);
            if (r != Result::ok) return r;
            if (be32(next) <= be32(b)) return Result::invalid;
            if (be32(next) == chunk) {
                ++mapping;
                r = read_box(f, mappings, map_offset + 12, b, 12);
                if (r != Result::ok) return r;
            }
        }
        if ((chunk == 1 && be32(b) != 1) || be32(b + 8) != 1 ||
            !(in_chunk = be32(b + 4)) || in_chunk > count - index) return Result::invalid;
        const unsigned stride = wide_offsets ? 8 : 4;
        r = read_box(f, chunks, uint64_t(chunk - 1) * stride + 8, b, stride);
        if (r != Result::ok) return r;
        offset = wide_offsets ? be64(b) : be32(b);
    }
    uint32_t size = fixed_size;
    if (!size) {
        r = read_box(f, sizes, uint64_t(index) * 4 + 12, b, 4);
        if (r != Result::ok) return r;
        size = be32(b);
    }
    if (!size || offset > f.size || size > f.size - offset) return Result::invalid;
    if (!time_left) {
        if (time_run == time_count) return Result::invalid;
        r = read_box(f, timing, uint64_t(time_run++) * 8 + 8, b, 8);
        if (r != Result::ok) return r;
        time_left = be32(b);
        delta = be32(b + 4);
        if (!time_left || time_left > count - index) return Result::invalid;
    }
    if (composition_count && !cts_left) {
        if (cts_run == composition_count) return Result::invalid;
        r = read_box(f, composition, uint64_t(cts_run++) * 8 + 8, b, 8);
        if (r != Result::ok) return r;
        cts_left = be32(b);
        const auto raw = be32(b + 4);
        cts = signed_cts && raw > INT32_MAX ? int64_t(raw) - (1LL << 32) : raw;
        if (!cts_left || cts_left > count - index) return Result::invalid;
    }
    if (dts > UINT64_MAX - delta || (cts > 0 && dts > UINT64_MAX - uint64_t(cts))) return Result::invalid;
    const auto pts = cts < 0 && uint64_t(-cts) > dts ? 0 : dts + uint64_t(cts);
    sample = {offset, to_us(pts, scale), size};
    if (sample.pts == UINT64_MAX) return Result::invalid;
    if (sync_count) {
        if (next_sync <= index && sync_run < sync_count) {
            r = read_box(f, sync, uint64_t(sync_run++) * 4 + 8, b, 4);
            if (r != Result::ok) return r;
            next_sync = be32(b);
            if (next_sync <= index || next_sync > count) return Result::invalid;
        }
        sample.key = next_sync == index + 1;
    }
    ++index;
    --in_chunk;
    --time_left;
    if (cts_left) --cts_left;
    offset += size;
    dts += delta;
    return Result::ok;
}

uint64_t Track::time(uint64_t pts) const {
    return pts >= edit_start ? pts - edit_start + edit_delay : edit_delay;
}

Result Movie::open(Reader& file) {
    uint8_t b[12];
    if (file.size < sizeof(b)) return Result::invalid;
    auto r = file.read(0, b, sizeof(b));
    if (r != Result::ok) return r;
    *this = {};
    avi = be32(b) == tag("RIFF") && be32(b + 8) == tag("AVI ");
    r = avi ? open_avi(file) : open_mp4(file);
    return r == Result::end ? Result::invalid : r;
}

Result Movie::open_mp4(Reader& f) {
    Box moov;
    auto r = child(f, {0, f.size, 0}, tag("moov"), moov);
    if (r != Result::ok) return r;
    Box mvhd;
    uint32_t movie_scale = 0;
    r = child(f, moov, tag("mvhd"), mvhd);
    if (r == Result::ok) {
        uint8_t b[24];
        if ((r = read_box(f, mvhd, 0, b, 16)) != Result::ok) return r;
        if (b[0] == 1 && (r = read_box(f, mvhd, 16, b + 16, 8)) != Result::ok) return r;
        if (b[0] <= 1) movie_scale = be32(b + (b[0] ? 20 : 12));
    } else if (r != Result::end) return r;
    for (uint64_t at = moov.data; at < moov.end;) {
        Box track, mdia, handler;
        r = box_at(f, at, moov.end, track);
        if (r != Result::ok) return r;
        at = track.end;
        if (track.type != tag("trak")) continue;
        if ((r = child(f, track, tag("mdia"), mdia)) != Result::ok ||
            (r = child(f, mdia, tag("hdlr"), handler)) != Result::ok) return r;
        uint8_t type[4];
        r = read_box(f, handler, 8, type, 4);
        if (r != Result::ok) return r;
        const bool is_video = be32(type) == tag("vide");
        if (!is_video && be32(type) != tag("soun")) continue;
        auto& chosen = is_video ? video : audio;
        if (chosen.codec != Codec::none) continue;
        Track candidate;
        r = mp4_track(f, track, mdia, movie_scale, is_video, candidate);
        if (r == Result::ok) chosen = std::move(candidate);
        else if (r == Result::io) return r;
    }
    duration = video.duration;
    return video.codec != Codec::none ? Result::ok : Result::unsupported;
}

Result Movie::open_avi(Reader& f) {
    Box riff;
    auto r = riff_chunk(f, 0, f.size, riff, picture.next_riff);
    if (r != Result::ok || riff.size() < 4) return Result::invalid;
    picture.riff_end = riff.end;
    unsigned stream_number = 0;
    for (uint64_t at = riff.data + 4; at < riff.end;) {
        Box list;
        r = riff_chunk(f, at, riff.end, list, at);
        if (r != Result::ok) return r;
        if (list.type != tag("LIST")) continue;
        uint32_t type;
        if ((r = riff_list(f, list, type)) != Result::ok) return r;
        if (type == tag("movi")) {
            picture.offset = list.data;
            picture.ends[0] = list.end;
            picture.resumes[0] = at;
            picture.depth = 1;
            avi_start = sound = picture;
            break;
        }
        if (type != tag("hdrl")) continue;
        for (uint64_t pos = list.data; pos < list.end;) {
            Box stream_list;
            r = riff_chunk(f, pos, list.end, stream_list, pos);
            if (r != Result::ok) return r;
            if (stream_list.type != tag("LIST")) continue;
            if ((r = riff_list(f, stream_list, type)) != Result::ok) return r;
            if (type != tag("strl")) continue;
            const unsigned number = stream_number++;
            if (number >= 100) continue;
            Box header, format;
            for (uint64_t p = stream_list.data; p < stream_list.end;) {
                Box part;
                r = riff_chunk(f, p, stream_list.end, part, p);
                if (r != Result::ok) return r;
                if (part.type == tag("strh")) header = part;
                if (part.type == tag("strf")) format = part;
            }
            if (!header.size()) continue;
            uint8_t hdr[36], fmt[40];
            r = read_box(f, header, 0, hdr, sizeof(hdr));
            if (r != Result::ok) return r;
            if (be32(hdr) == tag("auds") && audio.codec == Codec::none && format.size() >= 16) {
                r = read_box(f, format, 0, fmt, 16);
                if (r != Result::ok) return r;
                const auto channels = le16(fmt + 2);
                const auto rate = le32(fmt + 4);
                if (le16(fmt) == 1 && (channels == 1 || channels == 2) &&
                    rate >= 8000 && rate <= 48000 && le16(fmt + 12) == channels * 2 &&
                    le16(fmt + 14) == 16) {
                    audio.codec = Codec::pcm;
                    audio.channels = uint8_t(channels);
                    audio.scale = rate;
                    audio_stream = number;
                }
                continue;
            }
            if (be32(hdr) != tag("vids") || video.codec != Codec::none) continue;
            r = read_box(f, format, 0, fmt, sizeof(fmt));
            if (r != Result::ok) return r;
            auto codec = avi_codec(be32(fmt + 16));
            if (codec == Codec::none) codec = avi_codec(be32(hdr + 4));
            if (codec == Codec::none) continue;
            const uint32_t w = le32(fmt + 4), h = le32(fmt + 8);
            video.width = w;
            video.height = h > INT32_MAX ? 0u - h : h;
            frame_scale = le32(hdr + 20);
            frame_rate = le32(hdr + 24);
            if (!w || !video.height || !frame_scale || !frame_rate) return Result::invalid;
            video.codec = codec;
            video_stream = number;
            duration = avi_pts(le32(hdr + 32));
            if (codec == Codec::h264 && format.size() > 40) {
                const auto size = format.size() - 40;
                if (size > 4096) return Result::unsupported;
                std::vector<uint8_t> extra(size_t(size), 0);
                r = read_box(f, format, 40, extra.data(), extra.size());
                if (r != Result::ok) return r;
                if (extra[0] == 1) {
                    if (!avcc(extra.data(), extra.size(), video)) return Result::invalid;
                } else if (extra.size() >= 4 &&
                           (be32(extra.data()) >> 8 == 1 || be32(extra.data()) == 1)) {
                    video.parameters = std::move(extra);
                }
            }
        }
    }
    return video.codec != Codec::none && picture.depth ? Result::ok : Result::unsupported;
}

uint64_t Movie::avi_pts(uint64_t index) const {
    if (index > UINT64_MAX / frame_scale) return UINT64_MAX;
    return to_us(index * frame_scale, frame_rate);
}

Result Movie::next(Reader& f, Sample& sample) {
    return avi ? next_avi(f, picture, video_stream, false, sample) : video.next(f, sample);
}

Result Movie::next_audio(Reader& f, Sample& sample) {
    if (audio.codec == Codec::none) return Result::end;
    return avi ? next_avi(f, sound, audio_stream, true, sample) : audio.next(f, sample);
}

Result Movie::next_avi(Reader& f, AviCursor& c, unsigned stream, bool pcm, Sample& sample) {
    // Yield after a batch of irrelevant chunks, including files with sparse
    // video or many interleaved audio/index chunks.
    for (unsigned budget = 0; budget < 64; ++budget) {
        if (!c.depth && c.offset == c.riff_end) {
            if (c.next_riff == f.size) return Result::end;
            Box riff;
            auto r = riff_chunk(f, c.next_riff, f.size, riff, c.next_riff);
            if (r != Result::ok) return r;
            uint32_t type;
            if (riff.type != tag("RIFF")) continue;
            if ((r = riff_list(f, riff, type)) != Result::ok) return r;
            if (type != tag("AVIX")) continue;
            c.riff_end = riff.end;
            c.offset = riff.data;
        }
        const auto end = c.depth ? c.ends[c.depth - 1] : c.riff_end;
        if (c.offset == end && c.depth) {
            c.offset = c.resumes[--c.depth];
            continue;
        }
        Box chunk;
        auto r = riff_chunk(f, c.offset, end, chunk, c.offset);
        if (r != Result::ok) return r;
        if (chunk.type == tag("LIST")) {
            uint32_t type;
            if ((r = riff_list(f, chunk, type)) != Result::ok) return r;
            if (type == tag("movi") || (type == tag("rec ") && c.depth)) {
                if (c.depth == c.ends.size()) return Result::invalid;
                c.ends[c.depth] = chunk.end;
                c.resumes[c.depth++] = c.offset;
                c.offset = chunk.data;
            }
        } else if (c.depth && (chunk.type >> 24) == '0' + stream / 10 &&
                   ((chunk.type >> 16) & 255) == '0' + stream % 10) {
            const auto type = chunk.type & 65535;
            if (pcm ? type != (tag("00wb") & 65535)
                    : type != (tag("00dc") & 65535) && type != (tag("00db") & 65535)) continue;
            uint64_t pts;
            if (pcm) {
                const auto stride = audio.channels * 2;
                if (chunk.size() % stride) return Result::invalid;
                pts = to_us(c.units, audio.scale);
                c.units += chunk.size() / stride;
            } else {
                pts = avi_pts(c.units++);
            }
            if (pts == UINT64_MAX) return Result::invalid;
            if (!chunk.size()) continue;
            sample = {chunk.data, pts, uint32_t(chunk.size())};
            return Result::ok;
        }
    }
    return Result::retry;
}

namespace {
Result avi_key(Reader& file, const Sample& sample, unsigned nal_length, bool& key) {
    key = false;
    if (nal_length) {
        uint8_t b[5];
        for (uint32_t at = 0; at < sample.size;) {
            if (sample.size - at <= nal_length) return Result::invalid;
            auto r = file.read(sample.offset + at, b, nal_length + 1);
            if (r != Result::ok) return r;
            uint32_t size = 0;
            for (unsigned i = 0; i < nal_length; ++i) size = (size << 8) | b[i];
            if (!size || size > sample.size - at - nal_length) return Result::invalid;
            const unsigned type = b[nal_length] & 31;
            if (type >= 1 && type <= 5) {
                key = type == 5;
                return Result::ok;
            }
            at += nal_length + size;
        }
    } else {
        uint8_t data[512];
        uint32_t prefix = UINT32_MAX;
        for (uint32_t at = 0; at < sample.size;) {
            const auto n = std::min<uint32_t>(sizeof(data), sample.size - at);
            const auto r = file.read(sample.offset + at, data, n);
            if (r != Result::ok) return r;
            for (uint32_t i = 0; i < n; ++i) {
                if ((prefix & 0xffffff) == 1) {
                    const unsigned type = data[i] & 31;
                    if (type >= 1 && type <= 5) {
                        key = type == 5;
                        return Result::ok;
                    }
                }
                prefix = (prefix << 8) | data[i];
            }
            at += n;
        }
    }
    return Result::ok;
}
}

Movie::Cue Movie::capture(bool pcm) const {
    return pcm ? Cue{audio.cursor, sound} : Cue{video.cursor, picture};
}

void Movie::restore(bool pcm, const Cue& cue) {
    if (pcm) {
        audio.cursor = cue.mp4;
        sound = cue.avi;
    } else {
        video.cursor = cue.mp4;
        picture = cue.avi;
    }
}

void Movie::begin_seek(uint64_t target) {
    restore(false, {{}, avi_start});
    restore(true, {{}, avi_start});
    seek_target = target;
    seek_pts = seek_key_pts = seek_latest = seek_base_frame = 0;
    seek_video_done = seek_have_key = seek_have_picture = false;
}

Result Movie::seek_step(Reader& file) {
    for (unsigned i = 0; i < 32; ++i) {
        const auto before = capture(seek_video_done);
        Sample sample;
        auto r = seek_video_done ? next_audio(file, sample) : next(file, sample);
        if (r == Result::retry) return r;
        if (r != Result::ok && r != Result::end) return r;
        if (seek_video_done) {
            if (r == Result::end) return Result::ok;
            if (audio.codec == Codec::aac && sample.pts < audio.edit_start) continue;
            auto pts = audio.time(sample.pts);
            if (audio.codec == Codec::pcm)
                pts += to_us(sample.size / (audio.channels * 2), audio.scale);
            if (audio.codec == Codec::pcm ? pts <= seek_pts : pts < seek_pts) continue;
            restore(true, before);
            return Result::ok;
        }
        if (r == Result::ok) {
            const auto pts = video.time(sample.pts);
            if (video.codec == Codec::h264 && (!seek_have_key || pts <= seek_target)) {
                if (avi && (r = avi_key(file, sample, video.nal_length, sample.key)) != Result::ok)
                    return r;
                if (sample.key && (!seek_have_key || pts >= seek_key_pts)) {
                    seek_key = before;
                    seek_have_key = true;
                    seek_key_pts = pts;
                }
            }
            if (sample.pts < video.edit_start) continue;
            if (!seek_have_picture || pts >= seek_latest) {
                seek_picture = before;
                seek_have_picture = true;
                seek_latest = pts;
            }
            if (pts < seek_target) continue;
        }
        if (!seek_have_picture || (video.codec == Codec::h264 && !seek_have_key)) return Result::invalid;
        seek_pts = r == Result::end ? seek_latest :
            video.codec == Codec::mjpeg ? video.time(sample.pts) : seek_target;
        const auto& chosen = video.codec == Codec::h264 ? seek_key : seek_picture;
        seek_base_frame = chosen.avi.units;
        restore(false, chosen);
        seek_video_done = true;
    }
    return Result::retry;
}

bool frame_avc(std::vector<uint8_t>& input, uint8_t nal_length,
               std::vector<uint8_t>& expanded, size_t limit) {
    if (input.size() <= 16 || input.size() - 16 > limit || nal_length > 4) return false;
    if (!nal_length) {
        const uint8_t* b = input.data() + 16;
        const size_t size = input.size() - 16;
        return size >= 4 && !b[0] && !b[1] && (b[2] == 1 || (!b[2] && b[3] == 1));
    }
    if (nal_length != 4) expanded.resize(16);
    for (size_t at = 16; at < input.size();) {
        if (nal_length >= input.size() - at) return false;
        uint32_t length = 0;
        for (unsigned i = 0; i < nal_length; ++i) length = (length << 8) | input[at + i];
        if (!length || length > input.size() - at - nal_length || (input[at + nal_length] & 0x80)) return false;
        if (nal_length == 4) {
            std::memcpy(input.data() + at, "\0\0\0\1", 4);
        } else {
            if (expanded.size() - 16 + 4 + length > limit) return false;
            expanded.insert(expanded.end(), {0, 0, 0, 1});
            expanded.insert(expanded.end(), input.begin() + at + nal_length,
                            input.begin() + at + nal_length + length);
        }
        at += nal_length + length;
    }
    return true;
}
}
