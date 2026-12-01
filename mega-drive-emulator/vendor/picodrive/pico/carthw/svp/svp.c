/*
 * The SVP chip emulator
 *
 * Copyright (c) Gražvydas "notaz" Ignotas, 2008
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above copyright
 *       notice, this list of conditions and the following disclaimer in the
 *       documentation and/or other materials provided with the distribution.
 *     * Neither the name of the organization nor the
 *       names of its contributors may be used to endorse or promote products
 *       derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include <pico/pico_int.h>
#include <cpu/drc/cmn.h>
#include <stdlib.h>
#include "compiler.h"
#include "rom_pager.h"

#define SVP_CYCLES_LINE 850

svp_t *svp = NULL;
static int svp_dyn_ready = 0;

/* save state stuff */
typedef enum {
	CHUNK_IRAM = CHUNK_CARTHW,
	CHUNK_DRAM,
	CHUNK_SSP
} chunk_name_e;

static carthw_state_chunk svp_states[] =
{
	{ CHUNK_IRAM, 0x800,                 NULL },
	{ CHUNK_DRAM, sizeof(svp->dram),     NULL },
	{ CHUNK_SSP,  sizeof(svp->ssp1601) - sizeof(svp->ssp1601.drc),  NULL },
	{ 0,          0,                     NULL }
};


static void PicoSVPReset(void)
{
	elprintf(EL_SVP, "SVP reset");

	if (md_rom_active) {
		/* A paged ROM can expose one 4 KiB page at a time. */
		for (size_t offset = 0x800; offset < sizeof(svp->iram_rom); ) {
			size_t bytes = 4096 - (offset & 4095);
			memcpy(svp->iram_rom + offset, md_rom_pointer(offset, UINT32_MAX), bytes);
			offset += bytes;
		}
	}
	else {
		memcpy(svp->iram_rom + 0x800, Pico.rom + 0x800, 0x20000 - 0x800);
	}
	ssp1601_reset(&svp->ssp1601);
#ifdef _SVP_DRC
	if ((PicoIn.opt & POPT_EN_DRC) && svp_dyn_ready)
		ssp1601_dyn_reset(&svp->ssp1601);
#endif
}


static void PicoSVPLine(void)
{
	int count = 1;
#if defined(__arm__) || defined(PSP)
	// performance hack
	static int delay_lines = 0;
	delay_lines++;
	if ((Pico.m.scanline&0xf) != 0xf && Pico.m.scanline != 261 && Pico.m.scanline != 311)
		return;
	count = delay_lines;
	delay_lines = 0;
#endif

#ifdef _SVP_DRC
	if ((PicoIn.opt & POPT_EN_DRC) && svp_dyn_ready)
		ssp1601_dyn_run(SVP_CYCLES_LINE * count);
	else
#endif
	{
		ssp1601_run(SVP_CYCLES_LINE * count);
		svp_dyn_ready = 0; // just in case
	}

	// test mode
	//if (Pico.m.frame_count == 13) PicoIn.pad[0] |= 0xff;
}


static int PicoSVPDma(u32 source, int len, unsigned short **base, u32 *mask)
{
	if (source < Pico.romsize) // Rom
	{
		if (md_rom_active)
		{
			u32 delayed = (source & 0xfe0000) | ((source - 2) & 0x1ffff);
			*base = md_rom_dma_prepare(delayed, (unsigned)len);
		}
		else
			*base = (unsigned short *)(Pico.rom + (source & 0xfe0000));
		*mask = 0x1ffff;
		return source - 2;
	}
	else if ((source & 0xfe0000) == 0x300000)
	{
		elprintf(EL_VDPDMA|EL_SVP, "SVP DmaSlow from %06x, len=%i", source, len);
		*base = (unsigned short *)svp->dram;
		*mask = 0x1ffff;
		return source - 2;
	}
	else
		elprintf(EL_VDPDMA|EL_SVP|EL_ANOMALY, "SVP FIXME unhandled DmaSlow from %06x, len=%i", source, len);

	return 0;
}


void PicoSVPInit(void)
{
#ifdef _SVP_DRC
	// this is to unmap tcache and make
	// mem available for large ROMs, MCD, etc.
	drc_cmn_cleanup();
#endif
}

static void PicoSVPExit(void)
{
#ifdef _SVP_DRC
	ssp1601_dyn_exit();
#endif
	if (md_rom_active)
		free(svp);
	svp = NULL;
	carthw_chunks = NULL;
}


int PicoSVPStartup(void)
{
	elprintf(EL_STATUS, "SVP startup");

	if (md_rom_active)
		svp = calloc(1, sizeof(*svp));
	else if (PicoCartResize(Pico.romsize + sizeof(*svp) + _Alignof(svp_t) - 1) == 0) {
		uintptr_t address = (uintptr_t)(Pico.rom + Pico.romsize);
		address = (address + _Alignof(svp_t) - 1) & ~((uintptr_t)_Alignof(svp_t) - 1);
		svp = (svp_t *)address;
		memset(svp, 0, sizeof(*svp));
	}
	if (svp == NULL) {
		elprintf(EL_STATUS|EL_SVP, "OOM for SVP data");
		return -1;
	}

	// init SVP compiler
	svp_dyn_ready = 0;
#ifdef _SVP_DRC
	if (PicoIn.opt & POPT_EN_DRC) {
		if (ssp1601_dyn_startup()) {
			if (md_rom_active)
				free(svp);
			svp = NULL;
			return -1;
		}
		svp_dyn_ready = 1;
	}
#endif

	// init ok, setup hooks..
	PicoCartMemSetup = PicoSVPMemSetup;
	PicoDmaHook = PicoSVPDma;
	PicoResetHook = PicoSVPReset;
	PicoLineHook = PicoSVPLine;
	PicoCartUnloadHook = PicoSVPExit;

	// save state stuff
	svp_states[0].ptr = svp->iram_rom;
	svp_states[1].ptr = svp->dram;
	svp_states[2].ptr = &svp->ssp1601;
	carthw_chunks = svp_states;
	PicoIn.AHW |= PAHW_SVP;
	return 0;
}

