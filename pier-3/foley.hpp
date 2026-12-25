#pragma once
#include "sound_events.hpp"
#include <pxa/permission.hpp>
#include <pxa/assets.hpp>
#include <pxa/audio.hpp>
#include <cstdio>
#include "speech.hpp"
#include "voice_bank.hpp"
namespace tide {
struct Foley {
    std::optional<pxa::Permission> permission;
    std::optional<pxa::AudioSession> output;
    static_assert(Count <= 32, "Host resident sound handle limit");
    std::array<std::optional<pxa::Asset>, Count> clips;
    SoundEvents events;
    pxa::Context *context = nullptr;
    bool first = true;
    VoiceBank bank;
    bool awaitingVoice() const { return bank.waiting(); }
    pxa::Task<void> open(pxa::Context &c) {
        context = &c;
        auto p = co_await c.permissions().acquire("audio.playback", "media");
        if (!p) {
            (void)c.log().write(pxa::LogLevel::warning, "Tideport audio permission unavailable");
            co_return pxa::Result<void>{};
        }
        permission.emplace(std::move(*p));
        auto device = co_await c.audio().open(*permission);
        if (!device) {
            (void)c.log().write(pxa::LogLevel::warning, "Tideport audio unavailable");
            co_return pxa::Result<void>{};
        }
        auto graph = co_await device->graph(0);
        if (!graph)
            co_return pxa::Result<void>{};
        output.emplace(std::move(*device));
        (void)co_await bank.open(c, *permission);
        // Let the host allocate its decoder before the first drive. A short
        // two-note pier bell is also the game's audio logo. The caller can
        // enter while the display is locked, so defer this until foreground.
        ringOnArrival = true;
        int ready = 0;
        for (int i = 0; i < Count; i++) {
            char path[64];
            std::snprintf(path, sizeof(path), "assets/audio/%s.s16", sounds[i]);
            auto file = co_await c.assets().load(pxa::AssetKind::audio, path);
            if (file) {
                clips[i].emplace(std::move(*file));
                ++ready;
            } else {
                (void)c.log().write(pxa::LogLevel::warning, path);
            }
        }
        events.motor = events.ambient = Silence;
        char message[72];
        std::snprintf(message, sizeof message, "Tideport sound ready=%d/%d", ready, int(Count));
        (void)c.log().write(pxa::LogLevel::info, message);
        co_return pxa::Result<void>{};
    }
    // The host owns one streaming decoder. A dialogue always takes priority
    // over the car radio, and a paused radio resumes at the same sample.
    bool ringOnArrival = false;
    int playing = -1;
    bool suspended = false;
    int retry = 0;
    void stream(const World &w, int line, bool pauseRadio) {
        if (!output)
            return;
        int spoken = speech::cue(w, line);
        bool song = spoken < 0 && !w.story.showing && w.driving && w.station != World::stereoOff &&
                    w.talk == Conversation::None;
        bank.play(pauseRadio ? -1 : spoken);
        int wanted = song ? speech::radioStart + w.station : -1;
        if (ringOnArrival && !pauseRadio) {
            ringOnArrival = false;
            if (wanted < 0 && w.talk == Conversation::None && !w.story.showing) {
                auto ok = output->music("assets/audio/pier.ogg", false, -19 * 256);
                if (ok) {
                    playing = speech::bell;
                    (void)context->log().write(pxa::LogLevel::info, "Pier 03 pier bell ready");
                }
            }
        }
        if (playing == speech::bell && wanted < 0 && !pauseRadio && !w.story.showing && w.talk == Conversation::None)
            return;
        if (wanted == playing) {
            if (song && pauseRadio != suspended) {
                auto result = output->control_music(pauseRadio ? pxa::MusicAction::pause
                                                               : pxa::MusicAction::resume);
                if (result)
                    suspended = pauseRadio;
                else
                    stopStream();
            }
            return;
        }
        if (retry > 0 && wanted >= 0) {
            --retry;
            return;
        }
        stopStream();
        if (wanted < 0 || pauseRadio)
            return;
        char path[48];
        std::snprintf(path, sizeof path, "assets/audio/fm%d.ogg", w.station);
        auto result = output->music(path, true, CarMix::radio(w.station) * 256);
        char msg[96];
        std::snprintf(msg, sizeof msg, "Pier 03 stream %s status=%d", path,
                      result ? 0 : int(result.error()));
        (void)context->log().write(result ? pxa::LogLevel::info : pxa::LogLevel::warning, msg);
        if (result)
            playing = wanted;
        else
            retry = 4;
    }
    void stopStream() {
        if (output && playing >= 0)
            (void)output->control_music(pxa::MusicAction::stop);
        playing = -1;
        suspended = false;
        retry = 0;
    }
    void pause() {
        bank.play(-1);
        stopStream();
        if (output)
            for (int t = 0; t < 6; t++)
                (void)output->control_sound(pxa::SoundTrack(t), pxa::MusicAction::stop);
        events.motor = events.ambient = Silence;
    }
    void syncShot(const Film &film, float dt) {
        if (!output)
            return;
        filmSounds(film, dt, [&](Cue cue, int track, int volume, bool loop) {
            if (clips[cue])
                (void)output->sound_track(*clips[cue], pxa::SoundTrack(track), loop, volume * 256);
        });
    }
    int motorGain = -16;
    void tick(const World &w, bool stop, bool brake) {
        if (!output)
            return;
        const bool music = !stop && w.driving && w.station!=World::stereoOff &&
                           !suspended && playing==speech::radioStart+w.station;
        events.update(w, stop, brake, [&](Cue cue, int track, int volume, bool loop) {
            if (cue == Silence) {
                (void)output->control_sound(pxa::SoundTrack(track), pxa::MusicAction::stop);
                return;
            }
            if (!clips[cue])
                return;
            if (track==0 && loop)
                volume=CarMix::engine(cue,music);
            auto result = output->sound_track(*clips[cue], pxa::SoundTrack(track), loop, volume * 256);
            if (result && track==0 && loop) motorGain=volume;
            if (first && result) {
                (void)context->log().write(pxa::LogLevel::info, "Tideport sound playing");
                first = false;
            }
        });
        // Retune the playing loop in place. A station change at constant
        // speed must not restart the crank cycle or leave it ducked forever.
        if (events.motor!=Silence) {
            const int db=CarMix::engine(events.motor,music);
            if (db!=motorGain && output->control_sound(pxa::SoundTrack(0),pxa::MusicAction::gain,db*256))
                motorGain=db;
        }
    }
};
} // namespace tide
