/* PXA native GBA frontend. GPL-2.0-or-later. */
#pragma once
#include "pxa.h"

int32_t emu_gba_native_open(uint32_t token, uint64_t file, uint32_t bytes);
bool emu_gba_native_result(const pxa_event_t *event, uint32_t token, int32_t *status, uint64_t *handle);
void emu_gba_native_accept(uint64_t handle, const pxa_event_t *event);
