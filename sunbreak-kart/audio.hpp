#pragma once
namespace sound {
void load();
enum class Effect { impact, turbo, green, item, trick, land, lap, count };
void play(Effect effect);
void beep(int hertz, int millis);
extern bool enabled;
extern bool racing;
} // namespace sound
