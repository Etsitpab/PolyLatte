/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_RTORD_H
#define GX2_RTORD_H
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "gx2_rts1.h"

#define RTORD_MAXOPS 2048
#ifndef RTORD_NOW
#define RTORD_NOW() 0ull
#endif
#ifndef RTORD_SX
#define RTORD_SX 4
#endif
#ifndef RTORD_SY
#define RTORD_SY 4
#endif
#define RTORD_TW (1024 >> RTORD_SX)
#define RTORD_TH (512 >> RTORD_SY)
#define RTORD_NT (RTORD_TW * RTORD_TH)
#define RTORD_MAXL 254
#define RTORD_VW 1024
#define RTORD_VH 512
enum { RB_NONE = 0, RB_KIND, RB_RECT, RB_UNK, RB_PART, RB_X10, RB_CAP, RB_PIN, RB_XOWN, RB_SCI, RB_TW, RB_N };
static const char *const rtord_bname[RB_N] = { "none", "kind", "rect", "unk", "part", "x10", "cap", "pin", "xown", "sci", "tw" };

typedef struct {
	int w[4];
	int r[2][4];
	int16_t pr[4];
	uint8_t nr;
	uint8_t bar;
	uint8_t dstb:1;
	uint8_t rdw:1;
	uint8_t near:1;
	uint8_t hasw:1;
	uint8_t unkfp:1;
	uint8_t bbok:1;
	uint8_t prok:1;
} __attribute__((aligned(32))) rtord_in_t;
_Static_assert(sizeof(rtord_in_t) == 64, "rtord_in_t must be 64 bytes");

#define RT_WL(v) ((v) & 255u)
#define RT_RL(v) (((v) >> 8) & 255u)
#define RT_G(v)  (((v) >> 16) & 255u)
#define RT_W(v)  (((v) >> 24) & 15u)
#define RT_T(v)  ((v) >> 28)

typedef struct {
	int n, margin, pinon;
	rtord_in_t in[RTORD_MAXOPS];
	int perm[RTORD_MAXOPS];
	int win[RTORD_MAXOPS];
	int pos[RTORD_MAXOPS];
	uint8_t lvl[RTORD_MAXOPS];
	uint8_t bst[RTORD_MAXOPS];
	int nwin, levels, maxl, moved;
	unsigned nbar[RB_N];
	unsigned gen, rgen;
	uint32_t tl[RTORD_NT];
	int wall_all;
	unsigned long long tk[4];
} rtord_t;

static inline int rtord_flr(float x) { const int i = (int)x; return i - (x < (float)i); }
static inline int rtord_cel(float x) { const int i = (int)x; return i + (x > (float)i); }
#if defined(__powerpc__) && !defined(RTORD_NOFSEL)
static inline float rtord_fmin(float a, float b) { float r, d = a - b; __asm__("fsel %0,%1,%2,%3" : "=f"(r) : "f"(d), "f"(b), "f"(a)); return r; }
static inline float rtord_fmax(float a, float b) { float r, d = b - a; __asm__("fsel %0,%1,%2,%3" : "=f"(r) : "f"(d), "f"(b), "f"(a)); return r; }
#else
static inline float rtord_fmin(float a, float b) { return b < a ? b : a; }
static inline float rtord_fmax(float a, float b) { return b > a ? b : a; }
#endif
static inline float rtord_clampf(float x, int lo)
{
	return !(x >= -65536.0f) ? (lo ? -65536.0f : 65536.0f) : (x > 65536.0f ? 65536.0f : x);
}
static inline int rtord_wrect(rtord_in_t *in, float bx0, float by0, float bx1, float by1, int cx, int cy, int sw, int sh)
{
	bx0 = rtord_clampf(bx0, 1); by0 = rtord_clampf(by0, 1); bx1 = rtord_clampf(bx1, 0); by1 = rtord_clampf(by1, 0);
	const float fx0 = (float)cx, fy0 = (float)cy, fx1 = (float)(cx + sw), fy1 = (float)(cy + sh);
	float x0 = bx0 > fx0 ? bx0 : fx0, y0 = by0 > fy0 ? by0 : fy0;
	float x1 = bx1 < fx1 ? bx1 : fx1, y1 = by1 < fy1 ? by1 : fy1;
	int ok = x1 > x0 && y1 > y0;
	in->hasw = 0; in->near = 0; in->prok = 0;
	if (!ok) {
		x0 = bx0 - 1.0f > fx0 ? bx0 - 1.0f : fx0; y0 = by0 - 1.0f > fy0 ? by0 - 1.0f : fy0;
		x1 = bx1 + 1.0f < fx1 ? bx1 + 1.0f : fx1; y1 = by1 + 1.0f < fy1 ? by1 + 1.0f : fy1;
		if (x1 > x0 && y1 > y0) { ok = 1; in->near = 1; }
	}
	else {
		const int a = rtord_flr(bx0 + 0.5f), b = rtord_flr(by0 + 0.5f), c = rtord_flr(bx1 + 0.5f), d = rtord_flr(by1 + 0.5f);
		const int ix1 = cx + sw, iy1 = cy + sh;
		in->pr[0] = (int16_t)(a > cx ? a : cx); in->pr[1] = (int16_t)(b > cy ? b : cy);
		in->pr[2] = (int16_t)(c < ix1 ? c : ix1); in->pr[3] = (int16_t)(d < iy1 ? d : iy1);
		in->prok = 1;
	}
	if (!ok) return 0;
	in->w[0] = rtord_flr(x0); in->w[1] = rtord_flr(y0); in->w[2] = rtord_cel(x1); in->w[3] = rtord_cel(y1);
	if (in->w[0] < 0) in->w[0] = 0;
	if (in->w[1] < 0) in->w[1] = 0;
	if (in->w[2] > RTORD_VW) in->w[2] = RTORD_VW;
	if (in->w[3] > RTORD_VH) in->w[3] = RTORD_VH;
	in->hasw = in->w[2] > in->w[0] && in->w[3] > in->w[1];
	if (!in->hasw) in->near = 0;
	return in->near;
}

static inline int rtord_tr(const int *r, int g, int *tx0, int *ty0, int *tx1, int *ty1)
{
	int x0 = r[0] - g, y0 = r[1] - g, x1 = r[2] + g, y1 = r[3] + g;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > RTORD_VW) x1 = RTORD_VW;
	if (y1 > RTORD_VH) y1 = RTORD_VH;
	if (x1 <= x0 || y1 <= y0) return 0;
	*tx0 = x0 >> RTORD_SX; *tx1 = (x1 - 1) >> RTORD_SX; *ty0 = y0 >> RTORD_SY; *ty1 = (y1 - 1) >> RTORD_SY;
	return 1;
}
static inline void rtord_new_window(rtord_t *c)
{
	if (++c->gen > 255) {
		for (int i = 0; i < RTORD_NT; i++) c->tl[i] &= 0xff000000u;
		c->gen = 1;
	}
}
static inline void rtord_sortwin(rtord_t *c, int a, int b, int maxl)
{
	if (b - a == 1 || maxl == 0) { for (int k = a; k < b; k++) c->perm[k] = k; return; }
	int cnt[RTORD_MAXL + 2];
	memset(cnt, 0, (size_t)(maxl + 2) * sizeof cnt[0]);
	for (int k = a; k < b; k++) cnt[c->lvl[k] + 1]++;
	for (int l = 0; l <= maxl; l++) cnt[l + 1] += cnt[l];
	for (int k = a; k < b; k++) c->perm[a + cnt[c->lvl[k]]++] = k;
}

static inline void rtord_run(rtord_t *c)
{
	const int n = c->n, m = c->margin;
	if (++c->rgen > 15) { memset(c->tl, 0, sizeof c->tl); c->rgen = 1; c->gen = 0; }
	const uint32_t rg = c->rgen;
	c->wall_all = 0;
	memset(c->nbar, 0, sizeof c->nbar);
	c->nwin = 1; c->levels = 0; c->maxl = 0; c->moved = 0;
	rtord_new_window(c);
	int wstart = 0, wmax = 0;
	c->tk[0] = c->tk[1] = c->tk[2] = c->tk[3] = 0;
	for (int o = 0; o < n; o++) {
		const unsigned long long s0 = RTORD_NOW();
		const rtord_in_t *in = &c->in[o];
		int reason = in->bar, l = 0, wtx0 = 0, wty0 = 0, wtx1 = -1, wty1 = -1;
		if (!reason && in->nr) {
			int pin = c->pinon && c->wall_all;
			uint32_t hit = 0;
			for (int i = 0; i < in->nr; i++) {
				int tx0, ty0, tx1, ty1;
				if (!rtord_tr(in->r[i], 0, &tx0, &ty0, &tx1, &ty1)) continue;
				for (int y = ty0; y <= ty1; y++) {
					uint32_t *row = c->tl + y * RTORD_TW;
					for (int x = tx0; x <= tx1; x++) {
						const uint32_t v = row[x];
						hit |= (RT_W(v) == rg);
						if (!c->pinon && RT_G(v) == c->gen && (int)RT_WL(v) > l) l = (int)RT_WL(v);
						row[x] = (v & 0x0fffffffu) | (rg << 28);
					}
				}
			}
			if (c->pinon && (pin || hit)) reason = RB_PIN;
		}
		const unsigned long long s1 = RTORD_NOW();
		int wt0x = 0, wt0y = 0, wt1x = -1, wt1y = -1, has = 0;
		int cx0 = 0, cy0 = 0, cx1 = -1, cy1 = -1;
		if (in->hasw) {
			has = rtord_tr(in->w, m, &wt0x, &wt0y, &wt1x, &wt1y);
			if (has) { if (m == 0) { cx0 = wt0x; cy0 = wt0y; cx1 = wt1x; cy1 = wt1y; } else rtord_tr(in->w, 0, &cx0, &cy0, &cx1, &cy1); }
		}
		if (!reason && has) {
			const int rdw = in->rdw, chktw = 1;
			for (int y = wt0y; y <= wt1y; y++) {
				const uint32_t *row = c->tl + y * RTORD_TW;
				const int crow = chktw && y >= cy0 && y <= cy1;
				for (int x = wt0x; x <= wt1x; x++) {
					const uint32_t v = row[x];
					if (RT_G(v) == c->gen) {
						const int wl1 = (int)RT_WL(v), rl1 = (int)RT_RL(v);
						int q = rdw ? wl1 : (wl1 ? wl1 - 1 : 0);
						if (rl1 > q + 1) q = rl1 - 1;
						if (q > l) l = q;
					}
					if (crow && x >= cx0 && x <= cx1 && RT_T(v) == rg) reason = RB_TW;
				}
			}
			if (!reason && l > RTORD_MAXL) reason = RB_CAP;
		}
		const unsigned long long s2 = RTORD_NOW();
		if (reason) {
			if (o > wstart) {
				rtord_sortwin(c, wstart, o, wmax);
				c->levels += wmax; if (wmax > c->maxl) c->maxl = wmax;
				c->nwin++;
			}
			wstart = o; wmax = 0; l = 0;
			rtord_new_window(c);
			c->nbar[reason]++;
		}
		c->bst[o] = (uint8_t)reason;
		c->win[o] = c->nwin - 1;
		c->lvl[o] = (uint8_t)l;
		if (l > wmax) wmax = l;
		const unsigned long long s3 = RTORD_NOW();
		if (has) {
			const int rdw = in->rdw;
			wtx0 = cx0; wty0 = cy0; wtx1 = cx1; wty1 = cy1;
			const uint32_t gn = c->gen, lv1 = (uint32_t)(l + 1);
			for (int y = wt0y; y <= wt1y; y++) {
				uint32_t *row = c->tl + y * RTORD_TW;
				const int core_row = y >= wty0 && y <= wty1;
				for (int x = wt0x; x <= wt1x; x++) {
					uint32_t v = row[x], wl1 = 0, rl1 = 0;
					if (RT_G(v) == gn) { wl1 = RT_WL(v); rl1 = RT_RL(v); }
					if (wl1 < lv1) wl1 = lv1;
					if (rdw && rl1 < lv1) rl1 = lv1;
					v = (v & 0xff000000u) | (gn << 16) | (rl1 << 8) | wl1;
					if (core_row && x >= wtx0 && x <= wtx1) v = (v & 0xf0ffffffu) | (rg << 24);
					row[x] = v;
				}
			}
		}
		if (in->unkfp) c->wall_all = 1;
		{ const unsigned long long s4 = RTORD_NOW(); c->tk[0] += s1 - s0; c->tk[1] += s2 - s1; c->tk[3] += s3 - s2; c->tk[2] += s4 - s3; }
	}
	const unsigned long long sf = RTORD_NOW();
	if (n > wstart) {
		rtord_sortwin(c, wstart, n, wmax);
		c->levels += wmax; if (wmax > c->maxl) c->maxl = wmax;
	}
	for (int k = 0; k < n; k++) if (c->perm[k] != k) c->moved++;
	c->tk[3] += RTORD_NOW() - sf;
}

static inline int rtord_conflict(const rtord_t *c, int i, int j)
{
	const rtord_in_t *a = &c->in[i], *b = &c->in[j];
	if (a->unkfp || b->unkfp) return 1;
	if (a->hasw && b->hasw && rts1_meet(a->w, c->margin, b->w)) return 1;
	if (b->hasw) for (int k = 0; k < a->nr; k++) if (rts1_meet(b->w, 0, a->r[k])) return 1;
	if (a->hasw) for (int k = 0; k < b->nr; k++) if (rts1_meet(a->w, 0, b->r[k])) return 1;
	return 0;
}
static inline unsigned rtord_check(rtord_t *c, int *fi, int *fj)
{
	int *const pos = c->pos;
	unsigned viol = 0;
	for (int k = 0; k < c->n; k++) pos[c->perm[k]] = k;
	for (int i = 0; i < c->n; i++)
		for (int j = i + 1; j < c->n; j++) {
			if (pos[j] > pos[i]) continue;
			if (c->win[i] != c->win[j] || rtord_conflict(c, i, j)) {
				if (!viol && fi) { *fi = i; *fj = j; }
				viol++;
			}
		}
	return viol;
}
static inline int rtord_inject(rtord_t *c, int *fi, int *fj)
{
	int *const pos = c->pos;
	for (int k = 0; k < c->n; k++) pos[c->perm[k]] = k;
	for (int j = 1; j < c->n; j++)
		for (int i = j - 1; i >= 0 && i >= j - 16; i--)
			if (c->win[i] == c->win[j] && pos[i] < pos[j] && rtord_conflict(c, i, j)) {
				int t = c->perm[pos[i]]; c->perm[pos[i]] = c->perm[pos[j]]; c->perm[pos[j]] = t;
				if (fi) { *fi = i; *fj = j; }
				return 1;
			}
	return 0;
}
static inline int rtord_syncs(const rtord_t *c, const int *order)
{
	int list[RTS1_MAX][4], nl = 0, gd = 1, syncs = 0;
	for (int k = 0; k < c->n; k++) {
		const rtord_in_t *in = &c->in[order ? order[k] : k];
		if (in->bar == RB_KIND) { gd = 1; continue; }
		if (in->dstb) {
			int hit = gd;
			if (in->near) hit = 1;
			else if (in->hasw) for (int i = 0; i < nl && !hit; i++) if (rts1_meet(list[i], c->margin, in->w)) hit = 1;
			if (hit && (in->hasw || in->near)) { syncs++; nl = 0; gd = 0; }
		}
		if (in->unkfp) gd = 1;
		else if (in->hasw && !in->near) {
			if (nl < RTS1_MAX) { for (int q = 0; q < 4; q++) list[nl][q] = in->w[q]; nl++; }
			else gd = 1;
		}
	}
	return syncs;
}
#define RTGATE_ON_A 9500
#define RTGATE_ON_B 45
#define RTGATE_OFF_A 7200
#define RTGATE_OFF_B 34
#define RTGATE_PERIOD 32
enum { RTG_APPLY = 0, RTG_OFF, RTG_PROBE, RTG_PROBE_N };
typedef struct {
	int on;
	int have;
	unsigned ema16;
	unsigned since;
	int lastn;
} rtgate_t;
static inline int rtgate_decide(rtgate_t *g, int n)
{
	if (!g->on) return RTG_OFF;
	if (g->lastn > 0) {
		const int d = n > g->lastn ? n - g->lastn : g->lastn - n;
		if (4 * d > g->lastn) { g->since = 0; g->lastn = n; return RTG_PROBE_N; }
	}
	if (++g->since >= RTGATE_PERIOD) { g->since = 0; g->lastn = n; return RTG_PROBE; }
	return RTG_APPLY;
}
static inline int rtgate_sample_k(rtgate_t *g, int n, unsigned s_in, int kind)
{
	const int s16 = (int)(s_in > 1000000u ? 1000000u : s_in) * 16;
	const unsigned long long off16 = 16ull * (unsigned)(RTGATE_OFF_A + RTGATE_OFF_B * n);
	if (!g->have) { g->ema16 = (unsigned)s16; g->have = 1; }
	else if (g->on && (kind == RTG_PROBE_N || 1000ull * (unsigned)s16 < off16)) g->ema16 = (unsigned)s16;
	else g->ema16 = (unsigned)((int)g->ema16 + (s16 - (int)g->ema16) / 4);
	if (!g->on && 1000ull * g->ema16 >= 16ull * (unsigned)(RTGATE_ON_A + RTGATE_ON_B * n)) { g->on = 1; g->since = 0; g->lastn = n; return 1; }
	if (g->on && 1000ull * g->ema16 < off16) { g->on = 0; return -1; }
	return 0;
}
static inline int rtgate_sample(rtgate_t *g, int n, unsigned s_in) { return rtgate_sample_k(g, n, s_in, RTG_OFF); }
#endif
