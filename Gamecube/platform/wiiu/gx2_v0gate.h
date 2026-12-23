/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_V0GATE_H
#define GX2_V0GATE_H
enum { V0M_NONE = 0, V0M_SNAP = 1, V0M_DST = 2 };
static inline int gx2_v0m_gate(unsigned mode, unsigned tw, int on, int d_on)
{
	if (!on || (tw & 1u)) return V0M_NONE;
	if (mode == 16u || mode == 48u) return V0M_SNAP;
	if (mode == 32u && d_on) return V0M_DST;
	return V0M_NONE;
}
#endif
