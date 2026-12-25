#pragma once
#include <cstdint>
namespace tide {
// The unlit row uses the zero-intensity entries for sky sprites. The same
// indices in the lit rows are reserved for the cast. Index zero stays clear.
inline constexpr int atmosphere[][3] = {
    {0, 0, 0},       {61, 112, 164},  {78, 135, 183},  {99, 154, 195}, {129, 171, 199}, {154, 182, 199},
    {186, 192, 192}, {219, 188, 172}, {235, 189, 164}, {17, 26, 55},   {26, 39, 73},    {38, 52, 87},
    {51, 63, 99},    {66, 74, 109},   {80, 86, 120},   {111, 107, 134}};
inline constexpr uint8_t skinRamp[16][3] = {
    {0, 0, 0},      {77, 43, 31},   {96, 54, 38},   {113, 64, 45},
    {128, 73, 51},  {141, 82, 56},  {154, 90, 62},  {166, 98, 67},
    {177, 106, 72}, {187, 113, 78}, {196, 121, 84}, {205, 130, 91},
    {214, 139, 99}, {222, 150, 109},{231, 163, 122},{240, 178, 139}};
inline int paletteRGB(int i, int channel);

inline constexpr double hue[][3] = {{1, .98, .9},    {.63, .67, .65}, {.32, .44, .50},   {.85, .52, .30},
                                    {1, .80, .38},   {.70, .81, .94}, {.69, .145, .21},  {.36, .52, .48},
                                    {.83, .84, .83}, {.46, .65, .24}, {.57, .66, .76},   {1, .90, .69},
                                    {1, .34, .2},    {.76, .64, .43}, {.93, .659, .501}, {1, 1, 1}};
inline int paletteRGB(int i, int channel) {
    return i % 16 ? int(hue[i / 16][channel] * 17 * (i % 16)) : atmosphere[i / 16][channel];
}
} // namespace tide
