/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef DRTIGHT_H
#define DRTIGHT_H
#include <stdint.h>

static inline void drt_cells_or(uint32_t *map, int wpr, int cx0, int cy0,
				int cx1, int cy1)
{
	if (cx1 <= cx0 || cy1 <= cy0) return;
	for (int cy = cy0; cy < cy1; cy++) {
		uint32_t *row = map + (long)cy * wpr;
		for (int cx = cx0; cx < cx1;) {
			int wq = cx >> 5, lo = cx & 31;
			int n = 32 - lo;
			if (cx + n > cx1) n = cx1 - cx;
			uint32_t m = (n == 32) ? 0xffffffffu :
				     (((1u << n) - 1u) << lo);
			row[wq] |= m;
			cx += n;
		}
	}
}

static inline void drt_rect_px(uint32_t *map, int wpr, int vw, int vh,
			       int x0, int y0, int x1, int y1)
{
	if (y0 < 0) y0 = 0;
	if (y1 > vh) y1 = vh;
	if (x1 <= x0 || y1 <= y0) return;
	if (x1 - x0 >= vw) {
		x0 = 0;
		x1 = vw;
	} else {
		int o = x0 % vw;
		if (o < 0) o += vw;
		x1 = o + (x1 - x0);
		x0 = o;
	}
	if (x1 > vw) {
		drt_cells_or(map, wpr, 0, y0 >> 2, ((x1 - vw - 1) >> 2) + 1,
			     ((y1 - 1) >> 2) + 1);
		x1 = vw;
	}
	drt_cells_or(map, wpr, x0 >> 2, y0 >> 2, ((x1 - 1) >> 2) + 1,
		     ((y1 - 1) >> 2) + 1);
}

static inline void drt_mark_op(uint32_t *map, int wpr, int vw, int vh,
			       int rx0, int ry0, int rx1, int ry1,
			       int bpp, unsigned clutP, int noclut)
{
	drt_rect_px(map, wpr, vw, vh, rx0 - 4, ry0 - 4, rx1 + 4, ry1 + 4);
	if (bpp != 2 && !noclut) {
		int cx = (int)(clutP & 1023u), cy = (int)(clutP >> 10);
		drt_rect_px(map, wpr, vw, vh, cx, cy,
			    cx + (bpp == 1 ? 256 : 16), cy + 1);
	}
}

static inline int drt_band_extent(const uint32_t *map, int wpr, int band,
				  int *x0, int *x1)
{
	int lo = -1, hi = 0, n = 0;
	for (int wq = 0; wq < wpr; wq++) {
		uint32_t w = map[(long)band * wpr + wq];
		if (!w) continue;
		hi = wq * 32 + 31 - __builtin_clz(w);
		if (lo < 0) lo = wq * 32 + __builtin_ctz(w);
		n += __builtin_popcount(w);
	}
	if (lo < 0) { *x0 = *x1 = 0; return 0; }
	*x0 = lo * 4;
	*x1 = hi * 4 + 4;
	return n;
}

static inline int drt_band_newly(const uint32_t *cur, const uint32_t *prev,
				 int wpr, int band)
{
	uint32_t a = 0;
	for (int wq = 0; wq < wpr; wq++)
		a |= cur[(long)band * wpr + wq] & ~prev[(long)band * wpr + wq];
	return a != 0;
}

static inline unsigned drt_fbq_out_count(const uint32_t *tight, const uint32_t *unsynced,
					 int vw, int vh, int x0, int y0, int x1, int y1)
{
	int qx0 = x0 < 0 ? 0 : x0, qy0 = y0 < 0 ? 0 : y0;
	int qx1 = x1 > vw ? vw : x1, qy1 = y1 > vh ? vh : y1;
	const int wpw = (vw / 4) / 32, wpr = vw / 32;
	unsigned nout = 0;
	for (int cy = qy0 >> 2; qx1 > qx0 && cy <= (qy1 - 1) >> 2; cy++) {
		for (int cx = qx0 >> 2; cx <= (qx1 - 1) >> 2; cx++) {
			if (tight[cy * wpw + (cx >> 5)] & (1u << (cx & 31)))
				continue;
			int clear = 0;
			for (int y = cy * 4; y < cy * 4 + 4 && !clear; y++) {
				if (y < qy0 || y >= qy1) continue;
				uint32_t nib = (unsynced[y * wpr + (cx >> 3)] >>
						((cx & 7) * 4)) & 0xfu;
				uint32_t cm = 0xfu;
				for (int k = 0; k < 4; k++)
					if (cx * 4 + k < qx0 || cx * 4 + k >= qx1)
						cm &= ~(1u << k);
				if (~nib & cm) clear = 1;
			}
			nout += clear;
		}
	}
	return nout;
}

static inline void drt_cells_clr(uint32_t *map, int wpr, int cx0, int cy0,
				 int cx1, int cy1)
{
	if (cx1 <= cx0 || cy1 <= cy0) return;
	for (int cy = cy0; cy < cy1; cy++) {
		uint32_t *row = map + (long)cy * wpr;
		for (int cx = cx0; cx < cx1;) {
			int wq = cx >> 5, lo = cx & 31;
			int n = 32 - lo;
			if (cx + n > cx1) n = cx1 - cx;
			uint32_t m = (n == 32) ? 0xffffffffu :
				     (((1u << n) - 1u) << lo);
			row[wq] &= ~m;
			cx += n;
		}
	}
}

static inline void drt_stale_mark_ext(uint32_t *stale, int wpr, int band,
				      int lx0, int lx1, int tx0, int tx1)
{
	if (lx1 <= lx0) return;
	if (tx1 <= tx0) {
		drt_cells_or(stale, wpr, lx0 >> 2, band, lx1 >> 2, band + 1);
		return;
	}
	if (tx0 > lx0)
		drt_cells_or(stale, wpr, lx0 >> 2, band, tx0 < lx1 ? tx0 >> 2 : lx1 >> 2, band + 1);
	if (tx1 < lx1)
		drt_cells_or(stale, wpr, tx1 > lx0 ? tx1 >> 2 : lx0 >> 2, band, lx1 >> 2, band + 1);
}

static inline int drt_row_and_any(const uint32_t *a, const uint32_t *b, int wpr)
{
	uint32_t x = 0;
	for (int wq = 0; wq < wpr; wq++) x |= a[wq] & b[wq];
	return x != 0;
}

static inline int drt_row_any_set(const uint32_t *row, int cx0, int cx1)
{
	for (int cx = cx0; cx < cx1; cx++)
		if (row[cx >> 5] & (1u << (cx & 31))) return 1;
	return 0;
}

static inline int drt_row_any_clear(const uint32_t *row, int cx0, int cx1)
{
	for (int cx = cx0; cx < cx1; cx++)
		if (!(row[cx >> 5] & (1u << (cx & 31)))) return 1;
	return 0;
}

static inline int drt_patch_nonstale(const uint16_t *dr, const uint16_t *src,
				     int a, int b, const uint32_t *stale_row)
{
	for (int cx = a >> 2; cx <= (b - 1) >> 2; cx++) {
		if (stale_row[cx >> 5] & (1u << (cx & 31))) continue;
		int lo = cx * 4 > a ? cx * 4 : a, hi = cx * 4 + 4 < b ? cx * 4 + 4 : b;
		for (int x = lo; x < hi; x++)
			if (dr[x] != src[x]) return 1;
	}
	return 0;
}

static inline void drt_cover_mask(uint32_t *rowm, int wpr, const int (*iv)[2], int n)
{
	int a[3], b[3], m = 0;
	for (int i = 0; i < wpr; i++) rowm[i] = 0;
	for (int i = 0; i < n; i++) {
		if (iv[i][1] <= iv[i][0]) continue;
		int j = m++;
		while (j > 0 && a[j - 1] > iv[i][0]) { a[j] = a[j - 1]; b[j] = b[j - 1]; j--; }
		a[j] = iv[i][0]; b[j] = iv[i][1];
	}
	for (int i = 0; i < m;) {
		int lo = a[i], hi = b[i];
		for (i++; i < m && a[i] <= hi; i++)
			if (b[i] > hi) hi = b[i];
		drt_cells_or(rowm, wpr, (lo + 3) >> 2, 0, hi >> 2, 1);
	}
}

static inline void drt_band_settle(uint32_t *stale_row, const uint32_t *loose_row,
				   const uint32_t *cov_row, int wpr, int tsync)
{
	for (int w = 0; w < wpr; w++) {
		uint32_t s = stale_row[w];
		if (tsync) s |= loose_row[w];
		stale_row[w] = s & ~cov_row[w];
	}
}

#define DRT_PH_L 0
#define DRT_PH_T 1
#define DRT_BURST 16
#define DRT_TAIL_K 16
#define DRT_ENTER_N 3
#define DRT_K_T 0
#define DRT_K_LB 1
#define DRT_K_L0 2
#define DRT_K_SEED 3
struct drt_ph { int ph, b, tt, lrun; };

static inline int drt_ph_kind(const struct drt_ph *s, int seed)
{
	if (seed) return DRT_K_SEED;
	if (s->ph == DRT_PH_T) return DRT_K_T;
	return s->b > 0 ? DRT_K_LB : DRT_K_L0;
}

static inline int drt_ph_step(struct drt_ph *s, int kind, int nunrec)
{
	switch (kind) {
	case DRT_K_T:
		if (nunrec) { s->tt = 0; s->b = DRT_BURST; }
		else if (++s->tt >= DRT_TAIL_K) {
			s->ph = DRT_PH_L; s->b = DRT_BURST; s->tt = 0; s->lrun = 0;
		}
		break;
	case DRT_K_LB:
		if (nunrec) {
			s->b = DRT_BURST;
			if (++s->lrun >= DRT_ENTER_N) { s->ph = DRT_PH_T; s->tt = 0; s->lrun = 0; }
		} else {
			s->lrun = 0;
			if (s->b > 0) s->b--;
		}
		break;
	case DRT_K_L0:
		s->lrun = 0;
		if (nunrec) s->b = DRT_BURST;
		break;
	default:
		s->lrun = 0;
		if (nunrec) s->b = DRT_BURST;
		else if (s->ph == DRT_PH_L && s->b > 0) s->b--;
		break;
	}
	return s->ph;
}

static inline unsigned drt_aud_row(const uint16_t *dr, const uint16_t *vr, const uint16_t *pr,
				   int wx0, int wx1, const uint32_t *map_row, int wpr,
				   uint32_t *stale_row, unsigned *nexam)
{
	unsigned ns = 0, ne = 0;
	for (int wq = 0; wq < wpr; wq++) {
		uint32_t m = map_row[wq];
		while (m) {
			int cx = wq * 32 + __builtin_ctz(m);
			m &= m - 1;
			ne++;
			for (int x = cx * 4; x < cx * 4 + 4; x++) {
				const uint16_t sv = (x >= wx0 && x < wx1) ? pr[x] : vr[x];
				if (dr[x] != sv) {
					ns++;
					stale_row[cx >> 5] |= 1u << (cx & 31);
					break;
				}
			}
		}
	}
	*nexam += ne;
	return ns;
}

static inline unsigned drt_aud_age(uint8_t *age, const uint32_t *exam_row, const uint32_t *stale_row, int wpr)
{
	unsigned mx = 0;
	for (int wq = 0; wq < wpr; wq++) {
		uint32_t e = exam_row[wq];
		while (e) {
			int b = __builtin_ctz(e);
			e &= e - 1;
			uint8_t *a = age + wq * 32 + b;
			if ((stale_row[wq] >> b) & 1) {
				if (*a < 255) (*a)++;
				if (*a > mx) mx = *a;
			} else
				*a = 0;
		}
	}
	return mx;
}
#endif
