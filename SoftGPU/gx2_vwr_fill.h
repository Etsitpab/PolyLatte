/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_VWR_FILL_H
#define GX2_VWR_FILL_H
#include <stdint.h>
#include <stddef.h>

#if defined(__powerpc__) || defined(__PPC__)
#define GX2_VWR_DCBZ(p) __asm__ volatile("dcbz 0,%0" : : "r"(p) : "memory")
#else
#define GX2_VWR_DCBZ(p) ((void)(p))
#endif

static inline void gx2_vwr_fill_row(uint16_t *d, int n, uint16_t v, int dz)
{
	const uint32_t pair = ((uint32_t)v << 16) | v;
	while (n > 0 && ((uintptr_t)d & 31)) { *d++ = v; n--; }
	while (n >= 16) {
		uint32_t *w = (uint32_t *)d;
		if (dz) GX2_VWR_DCBZ(d);
		w[0] = pair; w[1] = pair; w[2] = pair; w[3] = pair;
		w[4] = pair; w[5] = pair; w[6] = pair; w[7] = pair;
		d += 16; n -= 16;
	}
	while (n > 0) { *d++ = v; n--; }
}

static inline void gx2_vwr_fill_rect(uint16_t *vwr, int cx, int cy, int cw, int ch,
				     uint16_t v, int dz)
{
	for (int r = 0; r < ch; r++)
		gx2_vwr_fill_row(vwr + (cy + r) * 1024 + cx, cw, v, dz);
}
#endif
