#pragma once

#include "game.hpp"
#include <pxa/audio.hpp>
#include <pxa/permission.hpp>
#include <optional>

namespace pxa { class Context; }

namespace sky {

enum class AudioMode { all, effects, mute };

class FlightAudio {
public:
    pxa::Task<void> open(pxa::Context& ctx);
    void tick(const Game& game,bool pause,float dt);
    void suspend();
    void toggle();
    bool event(const pxa::Event& event);
    AudioMode mode() const { return selection; }
    bool unavailable() const { return failed; }

private:
    enum class Clip { cannon, missile, hit, explosion, eject, chute, boost, splash, land, count };
    void play(Clip clip,int quieter=0);
    void effects(const Game& game);
    void update_music(bool flying,bool pause);
    void stop_effects();
    void log(std::string_view message) const;

    pxa::Context* context=nullptr;
    std::optional<pxa::Permission> permission;
    std::optional<pxa::AudioSession> session;
    std::array<std::optional<pxa::Asset>,unsigned(Clip::count)> clips{};
    std::array<float,6> next_effect{};
    AudioMode selection=AudioMode::all;
    bool failed=false,paused=false,music_paused=false;
    bool boost=false;
    Phase phase=Phase::title;
    unsigned missiles=0,rival_missiles=0;
    unsigned reported=0;
    std::uint32_t last_effect=0;
    float clock=0,music_retry=0,last_elapsed=0;
    int music_track=-1;
    std::uint64_t music_instance=0;
};

} // namespace sky
