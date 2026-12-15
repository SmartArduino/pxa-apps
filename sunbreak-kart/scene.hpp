#pragma once
#include "race.hpp"
namespace coast {
constexpr int cover_width = 288, cover_height = 192;
constexpr int garage_width = 132, garage_height = 86;
struct RenderSize { int w, h; };
enum class Camera { chase, high, reverse };
void expand_pixels(void *output, int bytes, const uint8_t *packed, int packed_bytes);
void load_art();
const uint16_t *cover_pixels();
const uint16_t *garage_preview(Car car);
void render_race(uint16_t *surface, RenderSize frame, const Race &race, Camera camera,
                 float yaw, float camera_tilt, int detail);
} // namespace coast
