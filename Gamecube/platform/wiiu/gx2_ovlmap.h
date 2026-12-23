/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_OVLMAP_H
#define GX2_OVLMAP_H
#include <stdint.h>
#include <string.h>
#include <math.h>

#define OVL_CW 256
#define OVL_CH 128
#define OVL_NWORDS (OVL_CW * OVL_CH / 32)

enum { OVL_VRAM = 0, OVL_NR2 = 1, OVL_PAR = 2 };

#define OVL_TW 64
#define OVL_TH (OVL_CH / 4)
#define OVL_SAT_N 8
#define OVL_SAT_RETEST 32
typedef struct { uint16_t r[4]; uint8_t st, cnt; } ovl_sat_e;
typedef struct ovl_map {
	uint32_t f[OVL_NWORDS];
	uint32_t c[OVL_TH * 2];
	int16_t bb[4];
	uint8_t satn, pad_[3];
	ovl_sat_e sat[OVL_SAT_N];
	int32_t lk[4];
	uint8_t lkv, pad2_[3];
	struct ovl_map *mir;
} ovl_map_t;

static int ovl_fast = 1;
static unsigned ovl_st_marks, ovl_st_sat, ovl_st_fast, ovl_st_fine;
static unsigned ovl_st_rows;

static inline uint32_t ovl_runmask(int c0, int c1)
{
	const uint32_t hi = c1 >= 31 ? 0xffffffffu : ((1u << (c1 + 1)) - 1u);
	return hi & ~((1u << c0) - 1u);
}
static inline uint32_t ovl_tmask32(int t0, int t1, int h)
{
	const int lo = t0 > 32 * h ? t0 - 32 * h : 0, hi = t1 < 32 * h + 31 ? t1 - 32 * h : 31;
	return lo > hi ? 0u : ovl_runmask(lo, hi);
}
static inline int ovl_c_any(const ovl_map_t *m, int ty, int t0, int t1)
{
	return ((m->c[ty * 2] & ovl_tmask32(t0, t1, 0)) | (m->c[ty * 2 + 1] & ovl_tmask32(t0, t1, 1))) != 0;
}

static inline void ovl_zero_raw(ovl_map_t *m)
{
	memset(m->c, 0, sizeof m->c); memset(m->bb, 0, sizeof m->bb);
	memset(m->f, 0, sizeof m->f);
	memset(m->sat, 0, sizeof m->sat); m->satn = 0; m->lkv = 0;
}
static inline void ovl_fill_raw(ovl_map_t *m)
{
	for (int i = 0; i < OVL_TH * 2; i++) m->c[i] = 0xffffffffu;
	m->bb[0] = 0; m->bb[1] = 0; m->bb[2] = OVL_CW; m->bb[3] = OVL_CH;
	memset(m->f, 0xff, sizeof m->f);
	memset(m->sat, 0, sizeof m->sat); m->satn = 0; m->lkv = 0;
}
static inline void ovl_zero(ovl_map_t *m) { ovl_zero_raw(m); if (m->mir) ovl_zero_raw(m->mir); }
static inline void ovl_fill(ovl_map_t *m) { ovl_fill_raw(m); if (m->mir) ovl_fill_raw(m->mir); }

static inline void ovl_on_zero(int *unproven, int lever_on) { if (lever_on) *unproven = 0; }
static inline void ovl_on_lever(int *unproven, int lever_on) { if (!lever_on) *unproven = 1; }

static inline void ovl_set_cells_raw(ovl_map_t *m, int a, int b, int d, int e)
{
	const uint32_t tm0 = ovl_tmask32(a >> 2, b >> 2, 0), tm1 = ovl_tmask32(a >> 2, b >> 2, 1);
	for (int ty = d >> 2; ty <= e >> 2; ty++) { m->c[ty * 2] |= tm0; m->c[ty * 2 + 1] |= tm1; }
	if (m->bb[2] <= m->bb[0]) { m->bb[0] = (int16_t)a; m->bb[1] = (int16_t)d; m->bb[2] = (int16_t)(b + 1); m->bb[3] = (int16_t)(e + 1); }
	else {
		if (a < m->bb[0]) m->bb[0] = (int16_t)a;
		if (d < m->bb[1]) m->bb[1] = (int16_t)d;
		if (b + 1 > m->bb[2]) m->bb[2] = (int16_t)(b + 1);
		if (e + 1 > m->bb[3]) m->bb[3] = (int16_t)(e + 1);
	}
	for (int cy = d; cy <= e; cy++) {
		uint32_t *row = m->f + cy * (OVL_CW / 32);
		for (int w = a >> 5; w <= b >> 5; w++) {
			const int lo = w == (a >> 5) ? (a & 31) : 0;
			const int hi = w == (b >> 5) ? (b & 31) : 31;
			row[w] |= ovl_runmask(lo, hi);
		}
	}
}

static inline void ovl_mark_point(ovl_map_t *m, int x, int y)
{
	if ((unsigned)x >= 1024u || (unsigned)y >= 512u) return;
	const int a = x >> 2, d = y >> 2;
	ovl_st_marks++;
	if (m->f[d * (OVL_CW / 32) + (a >> 5)] & (1u << (a & 31))) return;
	m->c[(d >> 2) * 2 + (a >> 5 >> 2)] |= 1u << ((a >> 2) & 31);
	if (m->bb[2] <= m->bb[0]) { m->bb[0] = (int16_t)a; m->bb[1] = (int16_t)d; m->bb[2] = (int16_t)(a + 1); m->bb[3] = (int16_t)(d + 1); }
	else {
		if (a < m->bb[0]) m->bb[0] = (int16_t)a;
		if (d < m->bb[1]) m->bb[1] = (int16_t)d;
		if (a + 1 > m->bb[2]) m->bb[2] = (int16_t)(a + 1);
		if (d + 1 > m->bb[3]) m->bb[3] = (int16_t)(d + 1);
	}
	m->f[d * (OVL_CW / 32) + (a >> 5)] |= 1u << (a & 31);
	if (m->mir) ovl_set_cells_raw(m->mir, a, a, d, d);
}

static inline void ovl_mark_rows(ovl_map_t *m, int x0, int y0, int x1, int y1)
{
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > 1024) x1 = 1024;
	if (y1 > 512) y1 = 512;
	if (x1 <= x0 || y1 <= y0) return;
	const int a = x0 >> 2, b = (x1 - 1) >> 2, d = y0 >> 2, e = (y1 - 1) >> 2;
	ovl_set_cells_raw(m, a, b, d, e);
	ovl_st_marks++;
	if (m->mir) ovl_set_cells_raw(m->mir, a, b, d, e);
}
static inline void ovl_mark_cells(ovl_map_t *m, int cx0, int cy0, int cx1, int cy1)
{
	ovl_mark_rows(m, cx0 * 4, cy0 * 4, cx1 * 4, cy1 * 4);
}

static inline int ovl_all_cells(const ovl_map_t *m, int a, int b, int d, int e)
{
	for (int cy = d; cy <= e; cy++) {
		const uint32_t *row = m->f + cy * (OVL_CW / 32);
		for (int w = a >> 5; w <= b >> 5; w++) {
			const int lo = w == (a >> 5) ? (a & 31) : 0;
			const int hi = w == (b >> 5) ? (b & 31) : 31;
			const uint32_t mk = ovl_runmask(lo, hi);
			if ((row[w] & mk) != mk) return 0;
		}
	}
	return 1;
}
static inline int ovl_sat_hit(ovl_map_t *m, int a, int b, int d, int e)
{
	for (int i = 0; i < OVL_SAT_N; i++) {
		ovl_sat_e *t = &m->sat[i];
		if (t->st && t->r[0] == a && t->r[1] == b && t->r[2] == d && t->r[3] == e) {
			if (t->st == 1) return 1;
			if (++t->cnt >= OVL_SAT_RETEST) { t->cnt = 0; if (ovl_all_cells(m, a, b, d, e)) { t->st = 1; return 1; } }
			return 0;
		}
	}
	ovl_sat_e *t = &m->sat[m->satn];
	m->satn = (uint8_t)((m->satn + 1) % OVL_SAT_N);
	t->r[0] = (uint16_t)a; t->r[1] = (uint16_t)b; t->r[2] = (uint16_t)d; t->r[3] = (uint16_t)e; t->cnt = 0;
	t->st = ovl_all_cells(m, a, b, d, e) ? 1 : 2;
	return t->st == 1;
}

static inline int ovl_any_rect(const ovl_map_t *m, int x0, int y0, int x1, int y1, int fast, int *fine)
{
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > 1024) x1 = 1024;
	if (y1 > 512) y1 = 512;
	if (x1 <= x0 || y1 <= y0) return 0;
	const int cx0 = x0 >> 2, cx1 = (x1 - 1) >> 2;
	int cy0 = y0 >> 2;
	const int cy1 = (y1 - 1) >> 2;
	if (fast) {
		if (m->bb[2] <= m->bb[0] || cx1 < m->bb[0] || cx0 >= m->bb[2] || cy1 < m->bb[1] || cy0 >= m->bb[3]) return 0;
		int ty = cy0 >> 2;
		while (ty <= cy1 >> 2 && !ovl_c_any(m, ty, cx0 >> 2, cx1 >> 2)) ty++;
		if (ty > cy1 >> 2) return 0;
		if (ty * 4 > cy0) cy0 = ty * 4;
	}
	*fine = 1;
	for (int cy = cy0; cy <= cy1; cy++) {
		if (fast && !(cy & 3) && !ovl_c_any(m, cy >> 2, cx0 >> 2, cx1 >> 2)) { cy += 3; continue; }
		ovl_st_rows++;
		const uint32_t *row = m->f + cy * (OVL_CW / 32);
		for (int w = cx0 >> 5; w <= cx1 >> 5; w++) {
			const int lo = w == (cx0 >> 5) ? (cx0 & 31) : 0;
			const int hi = w == (cx1 >> 5) ? (cx1 & 31) : 31;
			if (row[w] & ovl_runmask(lo, hi)) return 1;
		}
	}
	return 0;
}

static inline int ovl_floor_f(float v)
{
	if (!(v == v)) return 0;
	if (v > 1048576.0f) return 1048576;
	if (v < -1048576.0f) return -1048576;
	const int i = (int)v;
	return i - (v < (float)i);
}
static inline int ovl_ceil_f(float v) { return -ovl_floor_f(-v); }
static inline int ovl_fdiv4(int v) { return v >= 0 ? v >> 2 : -((-v + 3) >> 2); }

static inline int ovl_op_rect(float bx0, float by0, float bx1, float by1, int ysh, int *x0, int *y0, int *x1, int *y1)
{
	if (bx0 != bx0 || bx1 != bx1 || by0 != by0 || by1 != by1) return -1;
	if (!(bx0 <= bx1) || !(by0 <= by1)) return 0;
	*x0 = ovl_floor_f(bx0) - 1; *y0 = ovl_floor_f(by0) - 1 + ysh;
	*x1 = ovl_ceil_f(bx1) + 1;  *y1 = ovl_ceil_f(by1) + 1 + ysh;
	return 1;
}

static inline void ovl_mark_op(ovl_map_t *m, float bx0, float by0, float bx1, float by1, int ysh)
{
	int x0, y0, x1, y1;
	const int r = ovl_op_rect(bx0, by0, bx1, by1, ysh, &x0, &y0, &x1, &y1);
	if (r < 0) ovl_fill(m);
	else if (r > 0) ovl_mark_rows(m, x0, y0, x1, y1);
}

static inline void ovl_mark_op_clip(ovl_map_t *m, float bx0, float by0, float bx1, float by1, int ysh, int cx0, int cy0, int cx1, int cy1)
{
	if (ovl_fast && m->lkv && !m->mir && m->lk[0] == cx0 && m->lk[1] == cy0 && m->lk[2] == cx1 && m->lk[3] == cy1) {
		const float q = bx0 + by0 + bx1 + by1;
		if (q == q) { ovl_st_sat++; return; }
	}
	int x0, y0, x1, y1;
	const int r = ovl_op_rect(bx0, by0, bx1, by1, ysh, &x0, &y0, &x1, &y1);
	if (r < 0) { ovl_fill(m); return; }
	if (r == 0) return;
	if (x0 < cx0) x0 = cx0;
	if (y0 < cy0) y0 = cy0;
	if (x1 > cx1) x1 = cx1;
	if (y1 > cy1) y1 = cy1;
	if (ovl_fast) {
		const int sx0 = cx0 < 0 ? 0 : cx0, sy0 = cy0 < 0 ? 0 : cy0, sx1 = cx1 > 1024 ? 1024 : cx1, sy1 = cy1 > 512 ? 512 : cy1;
		if (sx1 > sx0 && sy1 > sy0 && ovl_sat_hit(m, sx0 >> 2, (sx1 - 1) >> 2, sy0 >> 2, (sy1 - 1) >> 2)) {
			m->lk[0] = cx0; m->lk[1] = cy0; m->lk[2] = cx1; m->lk[3] = cy1; m->lkv = 1;
			ovl_st_sat++;
			if (m->mir) {
				int a = x0 < 0 ? 0 : x0, d = y0 < 0 ? 0 : y0, b = x1 > 1024 ? 1024 : x1, e = y1 > 512 ? 512 : y1;
				if (b > a && e > d) ovl_set_cells_raw(m->mir, a >> 2, (b - 1) >> 2, d >> 2, (e - 1) >> 2);
			}
			return;
		}
	}
	ovl_mark_rows(m, x0, y0, x1, y1);
}

static inline int ovl_scissor_cells(uint32_t x, uint32_t y, uint32_t w, uint32_t h, int hires, int vres, int *cx0, int *cy0, int *cx1, int *cy1)
{
	if (!w || !h || x > 65536u || y > 65536u || w > 65536u || h > 65536u || hires < 1 || vres < 1) return 0;
	*cx0 = (int)(x / (uint32_t)hires); *cx1 = (int)((x + w + (uint32_t)hires - 1) / (uint32_t)hires);
	*cy0 = (int)(y / (uint32_t)vres);  *cy1 = (int)((y + h + (uint32_t)vres - 1) / (uint32_t)vres);
	return 1;
}

static inline void ovl_fp(uint32_t woff, float umin, float umax, float vmin, float vmax, int *x0, int *x1, int *y0, int *y1)
{
	const int px = (int)(woff & 1023u), py = (int)(woff >> 10);
	int a = 0, b = 255, c = 0, d = 255;
	if (umin <= umax && vmin <= vmax) {
		a = ovl_floor_f(umin * 256.0f); b = ovl_floor_f(umax * 256.0f);
		c = ovl_floor_f(vmin * 256.0f); d = ovl_floor_f(vmax * 256.0f);
	}
	a -= 1; b += 1; c -= 1; d += 1;
	*x0 = px + ovl_fdiv4(a); *x1 = px + ovl_fdiv4(b) + 1;
	*y0 = py + c;            *y1 = py + d + 1;
}

static inline int ovl_any_fp(const ovl_map_t *m, int r1, int ysh, int x0, int x1, int y0, int y1, int fast, int *fine)
{
	int lx = x1 - x0, ly = y1 - y0;
	if (lx <= 0 || ly <= 0) return 0;
	if (lx > 1024) lx = 1024;
	if (ly > 512) ly = 512;
	const int xa = x0 & 1023, ya = y0 & 511;
	const int nx = (xa + lx > 1024) ? 2 : 1, ny = (ya + ly > 512) ? 2 : 1;
	for (int i = 0; i < nx; i++) {
		const int sx0 = i ? 0 : xa, sx1 = i ? xa + lx - 1024 : (nx == 2 ? 1024 : xa + lx);
		for (int j = 0; j < ny; j++) {
			int sy0 = j ? 0 : ya, sy1 = j ? ya + ly - 512 : (ny == 2 ? 512 : ya + ly);
			if (r1) { sy0 += ysh; sy1 += ysh; }
			if (ovl_any_rect(m, sx0, sy0, sx1, sy1, fast, fine)) return 1;
		}
	}
	return 0;
}

static inline int ovl_choose_x(const ovl_map_t *m, const ovl_map_t *r2m, uint32_t woff, int clutP, const float uvb[4], int ysh, int fast, int *fine)
{
	int ix0, ix1, iy0, iy1;
	ovl_fp(woff, uvb[0], uvb[1], uvb[2], uvb[3], &ix0, &ix1, &iy0, &iy1);
	const int cx = clutP & 1023, cy = clutP >> 10;
	if (ovl_any_fp(r2m, 0, 0, ix0, ix1, iy0, iy1, fast, fine) || ovl_any_fp(r2m, 0, 0, cx, cx + 16, cy, cy + 1, fast, fine))
		return OVL_PAR;
	if (ovl_any_fp(m, 1, ysh, ix0, ix1, iy0, iy1, fast, fine) || ovl_any_fp(m, 1, ysh, cx, cx + 16, cy, cy + 1, fast, fine))
		return OVL_NR2;
	return OVL_VRAM;
}
static inline int ovl_choose(const ovl_map_t *m, const ovl_map_t *r2m, uint32_t woff, int clutP, const float uvb[4], int ysh)
{
	int fine = 0;
	const int k = ovl_choose_x(m, r2m, woff, clutP, uvb, ysh, ovl_fast, &fine);
	if (ovl_fast) { if (fine) ovl_st_fine++; else ovl_st_fast++; }
	return k;
}

static inline int ovl_xchk_map(const ovl_map_t *m)
{
	int bad = 0, x0 = OVL_CW, y0 = OVL_CH, x1 = 0, y1 = 0;
	for (int ty = 0; ty < OVL_TH; ty++) {
		uint64_t c = 0;
		for (int cy = ty * 4; cy < ty * 4 + 4; cy++)
			for (int w = 0; w < OVL_CW / 32; w++) {
				const uint32_t v = m->f[cy * (OVL_CW / 32) + w];
				if (!v) continue;
				for (int n = 0; n < 8; n++) if ((v >> (n * 4)) & 15u) c |= (uint64_t)1 << (w * 8 + n);
				const int lo = w * 32 + __builtin_ctz(v), hi = w * 32 + 31 - __builtin_clz(v);
				if (lo < x0) x0 = lo;
				if (hi + 1 > x1) x1 = hi + 1;
				if (cy < y0) y0 = cy;
				if (cy + 1 > y1) y1 = cy + 1;
			}
		if ((uint32_t)c != m->c[ty * 2] || (uint32_t)(c >> 32) != m->c[ty * 2 + 1]) bad++;
	}
	if (x1 > x0 && (m->bb[0] > x0 || m->bb[1] > y0 || m->bb[2] < x1 || m->bb[3] < y1 || m->bb[2] <= m->bb[0])) bad++;
	if (m->mir && memcmp(m->f, m->mir->f, sizeof m->f)) bad++;
	return bad;
}

static inline int ovl_inj_first(ovl_map_t *m, int x0, int y0, int x1, int y1)
{
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > 1024) x1 = 1024;
	if (y1 > 512) y1 = 512;
	if (x1 <= x0 || y1 <= y0) return 0;
	for (int cy = y0 >> 2; cy <= (y1 - 1) >> 2; cy++)
		for (int cx = x0 >> 2; cx <= (x1 - 1) >> 2; cx++)
			if (m->f[cy * (OVL_CW / 32) + (cx >> 5)] & (1u << (cx & 31))) { m->c[(cy >> 2) * 2 + (cx >> 7)] &= ~(1u << ((cx >> 2) & 31)); return 1; }
	return 0;
}
#endif
