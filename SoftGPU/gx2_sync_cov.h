/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_SYNC_COV_H
#define GX2_SYNC_COV_H

#include <stdint.h>

static inline int gx2_cov_record_rows(const uint16_t *nv, uint16_t *vwr,
				      uint16_t *cov, int *ncov, int cov_max,
				      int vram_w, int vram_h,
				      int x, int y, int w, int h)
{
	int cx = x < 0 ? 0 : x, cw = w - (cx - x);
	if (cx + cw > vram_w) cw = vram_w - cx;
	if (cw < 0) cw = 0;
	int base = *ncov;
	uint16_t *cv = cov + base;
	int ok = *ncov + h * 2 <= cov_max;
	for (int r = 0; r < h; r++) {
		int yy = y + r, x0 = -1, x1 = -1;
		if (yy >= 0 && yy < vram_h && cw > 0) {
			const uint16_t *nr = nv + yy * vram_w + cx;
			uint16_t *wr = vwr + yy * vram_w + cx;
			for (int i = 0; i < cw; i++) {
				if (nr[i] != wr[i]) {
					if (x0 < 0) x0 = i;
					x1 = i + 1;
				}
				wr[i] = nr[i];
			}
		}
		if (ok) {
			cv[0] = x0 >= 0 ? cx + x0 : 0;
			cv[1] = x0 >= 0 ? cx + x1 : 0;
			cv += 2;
		}
	}
	if (!ok) return -1;
	*ncov = base + h * 2;
	return base;
}

static inline int gx2_cov_row_emit(const uint16_t *nr, const uint16_t *sr,
				   int x0, int x1, int *ex0, int *ex1)
{
	int sx0 = -1, sx1 = -1;
	for (int x = x0; x < x1; x++)
		if (nr[x] != sr[x]) {
			if (sx0 < 0) sx0 = x;
			sx1 = x + 1;
		}
	*ex0 = sx0; *ex1 = sx1;
	return sx0 >= 0;
}

static inline void gx2_cov_resync(const uint16_t *nv, uint16_t *sr,
				  const uint16_t *cov, int cov_h,
				  int vram_w, int cmy,
				  int mx, int my, int mw, int mh)
{
	for (int r = 0; r < cov_h; r++) {
		int y = cmy + r;
		if (y < my || y >= my + mh)
			continue;
		int x0 = cov[r * 2], x1 = cov[r * 2 + 1];
		if (x0 < mx) x0 = mx;
		if (x1 > mx + mw) x1 = mx + mw;
		if (x0 >= x1)
			continue;
		const uint16_t *nr = nv + y * vram_w + x0;
		uint16_t *wr = sr + y * vram_w + x0;
		for (int x = x0; x < x1; x++)
			wr[x - x0] = nr[x - x0];
	}
}

#endif
