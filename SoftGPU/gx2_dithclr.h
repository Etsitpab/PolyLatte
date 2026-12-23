/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_DITHCLR_H
#define GX2_DITHCLR_H
#include <stdint.h>
static inline int gx2_dith_neutral_clear(int dith, int blend, int nv, const uint32_t *vcol)
{
	if (!dith || blend != 0 || nv < 1) return dith;
	for (int i = 0; i < nv; i++)
		if ((vcol[i] & 0xffffffu) != 0x808080u) return dith;
	return 0;
}
#endif
