#include "audio.hpp"
#include "../common/pocket-play/runtime.hpp"
#include "../common/pocket-play/service-hooks.hpp"
#include "music.hpp"
#include "scene.hpp"
#include "pxa_audio.h"

namespace {
constexpr unsigned effects = unsigned(sound::Effect::count);
static_assert(sizeof(coast_music::cue_offsets) / sizeof(uint16_t) == effects + 1);
uint16_t cue_frame[effects]{};
uint64_t session = 0, retry_at = 0;
bool playing = false, staged = false;
coast_music::Cursor song;
int16_t block[320], previous_sample = 0;
uint64_t write_at = 0;
constexpr unsigned flush_token = 1041;
void clear_cues() {
    for (auto &at : cue_frame) at = 0;
}
void stop_music() {
    if (playing && session)
        pxa_audio_flush(flush_token, session);
    playing = staged = false;
    song = {};
    previous_sample = 0;
    clear_cues();
}
void mix_cues() {
    for (unsigned i = 0; i < effects; ++i) {
        using namespace coast_music;
        const unsigned start = cue_offsets[i], end = cue_offsets[i + 1];
        auto &at = cue_frame[i];
        if (!at) continue;
        for (unsigned j = 0; j < sizeof(block) / sizeof(block[0]); ++j) {
            const unsigned offset = start + (at - 1) / 2;
            const int a = int(cues[offset]) - 128;
            const int b = offset + 1 < end ? int(cues[offset + 1]) - 128 : 0;
            const int amplitude = at % 2 ? 160 * a : 80 * (a + b);
            block[j] = int16_t(std::clamp(int(block[j]) + amplitude, -32768, 32767));
            if (++at > (end - start) * 2) {
                at = 0;
                break;
            }
        }
    }
}
void stream_music(uint64_t now) {
    if (!playing) {
        playing = true;
        write_at = now;
        pocket::log("Kart: PCM music started");
    }
    // A small lead covers render and storage jitter. Never spin on a full
    // queue or skip a staged block when the fallback Host has four slots.
    if (write_at < now)
        write_at = now;
    for (int i = 0; i < 6 && write_at < now + 85000; ++i) {
        if (!staged) {
            // Three source samples span four samples at the 16 kHz device rate.
            int16_t decoded[240];
            song.render(decoded, 240);
            for (int i = 0, j = 0; i < 240; i += 3, j += 4) {
                const int a = decoded[i], b = decoded[i + 1], c = decoded[i + 2];
                block[j] = (previous_sample + 3 * a) / 4;
                block[j + 1] = (a + b) / 2;
                block[j + 2] = (3 * b + c) / 4;
                block[j + 3] = c;
                previous_sample = c;
            }
            mix_cues();
            staged = true;
        }
        int n = pxa_audio_write_pcm(session, reinterpret_cast<uint8_t *>(block), sizeof(block));
        if (n == PXA_STATUS_WOULD_BLOCK)
            break;
        if (n != sizeof(block)) {
            stop_music();
            retry_at = now + 1000000;
            break;
        }
        staged = false;
        write_at += 20000;
    }
}
} // namespace
namespace sound {
bool enabled = true, racing = false;
void load() {
    coast::expand_pixels(coast_music::music_data, sizeof(coast_music::music_data),
                        coast_music::music_packed, sizeof(coast_music::music_packed));
    coast::expand_pixels(coast_music::cues, sizeof(coast_music::cues),
                        coast_music::cues_packed, sizeof(coast_music::cues_packed));
}
void beep(int hertz, int millis) {
    if (enabled && session)
        pxa_audio_play_tone(session, 1, hertz, millis, -17 * 256, 4, 16, 0);
}
void play(Effect effect) {
    if (enabled && session && unsigned(effect) < effects)
        cue_frame[unsigned(effect)] = 1;
}
} // namespace sound
namespace game {
bool service_event(const pxa_event_t &e, bool, uint64_t) {
    return e.service == PXA_AUDIO_SERVICE && e.token == flush_token;
}
void service_update(bool foreground, uint64_t now) {
    uint64_t current = pocket::media_session();
    if (current != session) {
        playing = staged = false;
        session = current;
        song = {};
        previous_sample = 0;
        clear_cues();
        retry_at = 0;
    }
    if (!session)
        return;
    if (foreground && sound::enabled && sound::racing) {
        if (now >= retry_at)
            stream_music(now);
    } else if (playing)
        stop_music();
}
} // namespace game
