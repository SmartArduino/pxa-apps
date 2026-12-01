/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include "pxa_game_render_rgb565.h"
#include <stdint.h>

static inline int32_t emu_scale_rgb565_host(uint64_t context,
    const uint16_t *source, unsigned sw, unsigned sh, unsigned source_stride,
    uint16_t *target, unsigned width, unsigned height, unsigned target_stride) {
    uint8_t packet[PXA_GAME_RENDER_RGB565_HEADER_BYTES + PXA_GAME_RENDER_RGB565_COMMAND_BYTES];
    const pxa_game_render_rgb565_header_wire_t rectangle = {
        .magic = PXA_GAME_RENDER_RGB565_MAGIC, .version = 1, .count = 1,
        .target_offset = (uint32_t)(uintptr_t)target,
        .target_bytes = ((height - 1) * target_stride + width) * 2,
        .target_width = width, .target_height = height, .target_pitch = target_stride * 2,
    };
    const pxa_game_render_rgb565_command_wire_t command = {
        .kind = PXA_GAME_RENDER_RGB565_BLIT, .light = 255,
        .width = width, .height = height, .source_offset = (uint32_t)(uintptr_t)source,
        .source_bytes = ((sh - 1) * source_stride + sw) * 2,
        .source_width = sw, .source_height = sh, .source_pitch = source_stride * 2,
    };
    pxa_game_render_rgb565_header_encode(packet, sizeof(packet), &rectangle);
    pxa_game_render_rgb565_command_encode(packet + PXA_GAME_RENDER_RGB565_HEADER_BYTES,
        PXA_GAME_RENDER_RGB565_COMMAND_BYTES, &command);
    return pxa_game_render_execute_rgb565(context, packet, sizeof(packet));
}
