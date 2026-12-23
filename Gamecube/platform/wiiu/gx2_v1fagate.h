/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_V1FAGATE_H
#define GX2_V1FAGATE_H
#define V1FA_MF_OK (8u | 32u | 64u)
static inline int gx2_v1fa_gate(unsigned mode, int blend, unsigned mflags, unsigned tw, int texgrid, int on)
{
	return on && mode == 35u && blend >= 1 && blend <= 4 && !(tw & 1u) && !texgrid && !(mflags & ~V1FA_MF_OK);
}
static inline int gx2_v1fa_why(unsigned mode, int blend, unsigned mflags, unsigned tw, int texgrid)
{
	if (mode != 35u || blend < 1 || blend > 4) return 4;
	if (mflags & ~V1FA_MF_OK) return 1;
	if (tw & 1u) return 2;
	if (texgrid) return 3;
	return 0;
}
#define V1FAB_MF_OK (8u | 32u | 64u | 512u)
static inline int gx2_v1fab_gate(unsigned mode, int blend, unsigned mflags, unsigned tw, int texgrid, int on, int b_on)
{
	return on && b_on && mode == 35u && blend >= 1 && blend <= 4 && !(tw & 1u) && !texgrid
	       && (mflags & 512u) && !(mflags & ~V1FAB_MF_OK);
}
#endif
