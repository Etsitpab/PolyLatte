/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdint.h>
#include <stdio.h>
#include <wut.h>
#include <gx2/display.h>
#include <coreinit/time.h>

extern void SysPrintf(const char *fmt, ...);

void __real_GX2SetTVBuffer(void *, uint32_t, GX2TVRenderMode,
			   GX2SurfaceFormat, GX2BufferingMode);
void __real_GX2SetDRCBuffer(void *, uint32_t, GX2DrcRenderMode,
			    GX2SurfaceFormat, GX2BufferingMode);
void __real_GX2SetTVScale(uint32_t, uint32_t);
void __real_GX2SetDRCScale(uint32_t, uint32_t);
void __real_GX2SetTVEnable(BOOL);
void __real_GX2SetDRCEnable(BOOL);

#define NW 6
static struct { uint32_t a, b, c, d, e; int n; unsigned rep; } s_last[NW];

static void wlog(int slot, const char *name, uint32_t a, uint32_t b,
		 uint32_t c, uint32_t d, uint32_t e)
{
	uint32_t ms = (uint32_t)OSTicksToMilliseconds(OSGetSystemTime());
	if (s_last[slot].n &&
	    s_last[slot].a == a && s_last[slot].b == b &&
	    s_last[slot].c == c && s_last[slot].d == d &&
	    s_last[slot].e == e) {
		if (++s_last[slot].rep == 4)
			((void)0);
		else if (s_last[slot].rep > 4 && (s_last[slot].rep & 0x3f) == 0)
			((void)0);
		return;
	}
	if (s_last[slot].rep > 3)
		((void)0);
	s_last[slot].a = a; s_last[slot].b = b; s_last[slot].c = c;
	s_last[slot].d = d; s_last[slot].e = e;
	s_last[slot].n++; s_last[slot].rep = 0;
}

void __wrap_GX2SetTVBuffer(void *buffer, uint32_t size,
			   GX2TVRenderMode tvRenderMode,
			   GX2SurfaceFormat surfaceFormat,
			   GX2BufferingMode bufferingMode)
{
	wlog(0, "SetTVBuffer", (uint32_t)buffer, size,
		(uint32_t)tvRenderMode, (uint32_t)surfaceFormat,
		(uint32_t)bufferingMode);
	__real_GX2SetTVBuffer(buffer, size, tvRenderMode,
		surfaceFormat, bufferingMode);
}

void __wrap_GX2SetDRCBuffer(void *buffer, uint32_t size,
			    GX2DrcRenderMode drcRenderMode,
			    GX2SurfaceFormat surfaceFormat,
			    GX2BufferingMode bufferingMode)
{
	wlog(1, "SetDRCBuffer", (uint32_t)buffer, size,
		(uint32_t)drcRenderMode, (uint32_t)surfaceFormat,
		(uint32_t)bufferingMode);
	__real_GX2SetDRCBuffer(buffer, size, drcRenderMode,
		surfaceFormat, bufferingMode);
}

void __wrap_GX2SetTVScale(uint32_t x, uint32_t y)
{
	wlog(2, "SetTVScale", x, y, 0, 0, 0);
	__real_GX2SetTVScale(x, y);
}

void __wrap_GX2SetDRCScale(uint32_t x, uint32_t y)
{
	wlog(3, "SetDRCScale", x, y, 0, 0, 0);
	__real_GX2SetDRCScale(x, y);
}

void __wrap_GX2SetTVEnable(BOOL enable)
{
	wlog(4, "SetTVEnable", (uint32_t)enable, 0, 0, 0, 0);
	__real_GX2SetTVEnable(enable);
}

void __wrap_GX2SetDRCEnable(BOOL enable)
{
	wlog(5, "SetDRCEnable", (uint32_t)enable, 0, 0, 0, 0);
	__real_GX2SetDRCEnable(enable);
}
