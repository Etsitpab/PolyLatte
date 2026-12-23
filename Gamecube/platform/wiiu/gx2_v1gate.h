/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_V1GATE_H
#define GX2_V1GATE_H
enum { V1X_NONE = 0, V1X_V1 = 1, V1X_B = 2, V1X_T = 3, V1X_BT = 4 };
static inline int gx2_v1x_gate(unsigned mode, int blend, unsigned mflags, unsigned tw, int texgrid,
                               int on, int b_on, int t_on)
{
	if (!on || mode != 3u || blend != 0 || texgrid) return V1X_NONE;
	if (mflags & ~(unsigned)(8 | 64 | 512)) return V1X_NONE;
	{
		const int band = (mflags & 512u) != 0, win = (tw & 1u) != 0;
		if (!band && !win) return V1X_V1;
		if (band && !win) return b_on ? V1X_B : V1X_NONE;
		if (!band && win) return t_on ? V1X_T : V1X_NONE;
		return (b_on && t_on) ? V1X_BT : V1X_NONE;
	}
}
#endif
