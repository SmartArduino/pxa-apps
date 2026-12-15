/* SPDX-License-Identifier: GPL-3.0-or-later */
#define PORT_CUSTOM_FRONTEND 1
#include "../frontend.c"
#include <assert.h>

static const uint64_t raster_handle = UINT64_C(1) << 32;
static uint16_t source[4], target[30];
static unsigned calls, closes;
static int32_t status;

int32_t pxa_call(uint32_t route, uint64_t token, const uint8_t *data, uint32_t length) {
    assert(route == (PXA_CORE_SERVICE | PXA_CORE_CLOSE_HANDLE << 16));
    assert(!token && length == 8 && pxa_load_u64(data) == raster_handle);
    ++closes;
    return 0;
}

int32_t pxa_io(uint64_t handle, uint32_t operation, uint8_t *bytes, uint32_t length) {
    assert(handle == raster_handle && operation == PXA_GAME_RENDER_IO_EXECUTE_RGB565);
    assert(length == PXA_GAME_RENDER_RGB565_HEADER_BYTES + PXA_GAME_RENDER_RGB565_COMMAND_BYTES);
    pxa_game_render_rgb565_header_wire_t header;
    pxa_game_render_rgb565_command_wire_t command;
    assert(pxa_game_render_rgb565_header_decode(bytes, length, &header));
    assert(pxa_game_render_rgb565_command_decode(bytes + PXA_GAME_RENDER_RGB565_HEADER_BYTES,
        PXA_GAME_RENDER_RGB565_COMMAND_BYTES, &command));
    assert(header.target_offset == (uint32_t)(uintptr_t)(target + 6));
    assert(header.target_width == 4 && header.target_height == 3);
    assert(header.target_pitch == 12 && header.target_bytes == 32);
    assert(command.source_offset == (uint32_t)(uintptr_t)source);
    assert(command.source_width == 2 && command.source_height == 2);
    assert(command.source_pitch == 4 && command.source_bytes == sizeof(source));
    assert(command.kind == PXA_GAME_RENDER_RGB565_BLIT && command.light == 255);
    ++calls;
    return status ? status : (int32_t)length;
}

int main(void) {
    const nano_rect scaled = {0, 1, 4, 3}, unscaled = {0, 1, 2, 2};
    f.game_pixels = source;
    f.game_w = f.game_h = 2;
    f.video.width = 6;
    assert(!draw_game_host(target + 6, scaled) && !calls);
    f.raster = raster_handle;
    assert(!draw_game_host(target + 6, unscaled) && !calls);
    assert(draw_game_host(target + 6, scaled) && calls == 1 && f.native_frames == 1);
    status = PXA_STATUS_WOULD_BLOCK;
    assert(!draw_game_host(target + 6, scaled) && calls == 2 && f.raster && !closes);
    status = PXA_STATUS_UNSUPPORTED;
    assert(!draw_game_host(target + 6, scaled) && calls == 3 && !f.raster && closes == 1);
    assert(!draw_game_host(target + 6, scaled) && calls == 3 && f.native_frames == 1);
    return 0;
}
