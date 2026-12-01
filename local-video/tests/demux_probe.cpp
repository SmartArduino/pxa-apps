// SPDX-License-Identifier: MIT
#include "../demux.hpp"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace local_video;

class Input final : public Reader {
    std::FILE* file;

public:
    explicit Input(const char* path) : file(std::fopen(path, "rb")) {
        assert(file && !fseeko(file, 0, SEEK_END));
        const auto length = ftello(file);
        assert(length >= 0);
        size = length;
    }
    ~Input() { std::fclose(file); }
    Result read(uint64_t at, uint8_t* out, size_t bytes) override {
        if (at > size || bytes > size - at) return Result::invalid;
        return !fseeko(file, at, SEEK_SET) && std::fread(out, 1, bytes, file) == bytes
            ? Result::ok : Result::io;
    }
};

int main(int argc, char** argv) {
    assert(argc == 5);
    for (unsigned i = 0; i < 4; ++i) {
        Input file(argv[i + 1]);
        Movie movie;
        assert(movie.open(file) == Result::ok);
        assert(movie.video.width == 320 && movie.video.height == 180);
        assert(movie.avi == (i % 2 == 0));
        assert(movie.video.codec == (i < 2 ? Codec::mjpeg : Codec::h264));
        assert(movie.audio.codec == (movie.avi ? Codec::pcm : Codec::aac));
        assert(movie.duration >= 1900000 && movie.duration <= 2200000);
        std::vector<uint8_t> bytes, annex;
        unsigned frames = 0;
        for (;;) {
            Sample sample;
            const auto result = movie.next(file, sample);
            if (result == Result::retry) continue;
            if (result == Result::end) break;
            assert(result == Result::ok && sample.size <= 512u * 1024u);
            bytes.resize(sample.size + 16);
            assert(file.read(sample.offset, bytes.data() + 16, sample.size) == Result::ok);
            if (i >= 2)
                assert(frame_avc(bytes, movie.video.nal_length, annex, 512u * 1024u));
            else
                assert(bytes[16] == 0xff && bytes[17] == 0xd8);
            ++frames;
        }
        assert(frames == 30);
        uint64_t previous = 0;
        unsigned sound = 0;
        for (;;) {
            Sample sample;
            const auto result = movie.next_audio(file, sample);
            if (result == Result::retry) continue;
            if (result == Result::end) break;
            assert(result == Result::ok && sample.pts >= previous);
            previous = sample.pts;
            ++sound;
        }
        assert(sound > 10);
        for (const auto target : {1500000u, 450000u, 2200000u, 0u}) {
            movie.begin_seek(target);
            auto result = Result::retry;
            for (unsigned j = 0; j < 40 && result == Result::retry; ++j)
                result = movie.seek_step(file);
            assert(result == Result::ok);
            assert(movie.seek_time() <= 2000000);
            Sample picture, sound;
            while ((result = movie.next(file, picture)) == Result::retry) {}
            assert(result == Result::ok);
            if (movie.video.codec == Codec::mjpeg)
                assert(movie.video.time(picture.pts) == movie.seek_time());
            else if (!movie.avi)
                assert(picture.key && movie.video.time(picture.pts) <= movie.seek_time());
            while ((result = movie.next_audio(file, sound)) == Result::retry) {}
            assert(result == Result::ok || result == Result::end);
            if (result == Result::ok && movie.audio.codec == Codec::aac)
                assert(movie.audio.time(sound.pts) >= movie.seek_time());
        }

        // A truncated backing file must either fail open or stop before
        // exposing an out-of-range payload.
        file.size /= 2;
        if (movie.open(file) == Result::ok) {
            Sample sample;
            for (unsigned j = 0; j < 32; ++j) {
                const auto result = movie.next(file, sample);
                if (result == Result::end || result == Result::invalid) break;
                if (result == Result::ok)
                    assert(sample.offset <= file.size && sample.size <= file.size - sample.offset);
            }
        }
        std::printf("%s: %u video and %u audio samples\n", argv[i + 1], frames, sound);
    }
    std::vector<uint8_t> packet(16), expanded;
    packet.insert(packet.end(), {0, 2, 0x65, 0x12, 0, 1, 0x06});
    assert(frame_avc(packet, 2, expanded, 11) && expanded.size() == 27);
    assert(!frame_avc(packet, 2, expanded, 10));
    packet[17] = 100;
    assert(!frame_avc(packet, 2, expanded, 512));
}
