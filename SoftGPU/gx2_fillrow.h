/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_FILLROW_H
#define GX2_FILLROW_H

#define GX2_MK_FILLROW 2048

static inline int gx2_fr_clip(int *x, int *y, int *w, int *h)
{
	if (*x < 0) { *w += *x; *x = 0; }
	if (*y < 0) { *h += *y; *y = 0; }
	if (*x + *w > 1024) *w = 1024 - *x;
	if (*y + *h > 512) *h = 512 - *y;
	return *w > 0 && *h > 0;
}

static inline int gx2_fr_words(int cw, int ch, int crow)
{
	return crow ? cw : cw * ch;
}

static inline int gx2_fr_stride(int mw, int crow)
{
	return crow ? 0 : mw;
}
static inline long gx2_fr_off(int cpy_off, int mx, int my, int mw, int crow)
{
	return crow ? (long)cpy_off - mx
		    : (long)cpy_off - (long)my * mw - mx;
}

#endif
