/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_V1EGATE_H
#define GX2_V1EGATE_H
static inline int gx2_v1e_gate(unsigned mode, int blend, unsigned mflags, unsigned tw, int texgrid, int on)
{
	return on && mode == 2u && blend == 0 && !texgrid && !(tw & 1u) && !(mflags & ~(unsigned)(8 | 64));
}
#endif
