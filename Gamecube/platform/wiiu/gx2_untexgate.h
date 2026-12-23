/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_UNTEXGATE_H
#define GX2_UNTEXGATE_H
static inline int gx2_u0_gate(unsigned mode, int untex, unsigned tw, int on)
{
	return on && untex && mode == 0u && !(tw & 1u);
}
static inline int gx2_v0mh_gate(int v0m, unsigned mode, int blend, unsigned mflags, int on)
{
	return on && v0m == 1 && mode == 48u && blend == 2 && (mflags & 96u) == 96u;
}
#endif
