/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_PADMAP_H
#define WIIU_PADMAP_H

#include <math.h>
#include <stdint.h>
#include <string.h>
#include "wiiu_padroute.h"
#include "wui_pad.h"

#define WPM_A 0
#define WPM_B 1
#define WPM_X 2
#define WPM_Y 3
#define WPM_L 4
#define WPM_R 5
#define WPM_ZL 6
#define WPM_ZR 7
#define WPM_L3 8
#define WPM_R3 9
#define WPM_UP 10
#define WPM_DOWN 11
#define WPM_LEFT 12
#define WPM_RIGHT 13
#define WPM_PLUS 14
#define WPM_MINUS 15
#define WPM_NCTL 16

#define WPM_TARGETS 16

typedef struct {
	uint8_t use;
	uint8_t radial;
	float   on, off;
	uint16_t psx[4];
} wpm_stick;

typedef struct {
	uint16_t lut[2][256];
	wpm_stick stick[2];
	uint8_t identity;
} wpm_table;

static const uint8_t wpm_default_target[WPM_NCTL] = {
	14, 15, 13, 16,
	11, 12, 9, 10,
	2, 3, 5, 7, 8, 6,
	4, 1
};
static const uint8_t wpm_default_stick[4] = { 5, 7, 8, 6 };

static inline unsigned wpm_mask(unsigned target)
{
	return target >= 1 && target <= WPM_TARGETS ? 1u << (target - 1) : 0u;
}

#define WPM_C(h, bit, ctl) (((h) & (bit)) ? (1u << (ctl)) : 0u)

static inline unsigned wpm_ctl_vpad(unsigned hold)
{
	unsigned h = wprt_vpad_h(hold);
	return WPM_C(h, WPRT_VPAD_A, WPM_A) | WPM_C(h, WPRT_VPAD_B, WPM_B) |
	       WPM_C(h, WPRT_VPAD_X, WPM_X) | WPM_C(h, WPRT_VPAD_Y, WPM_Y) |
	       WPM_C(h, WPRT_VPAD_L, WPM_L) | WPM_C(h, WPRT_VPAD_R, WPM_R) |
	       WPM_C(h, WPRT_VPAD_ZL, WPM_ZL) | WPM_C(h, WPRT_VPAD_ZR, WPM_ZR) |
	       WPM_C(h, WPRT_VPAD_STICK_L, WPM_L3) | WPM_C(h, WPRT_VPAD_STICK_R, WPM_R3) |
	       WPM_C(h, WPRT_VPAD_UP, WPM_UP) | WPM_C(h, WPRT_VPAD_DOWN, WPM_DOWN) |
	       WPM_C(h, WPRT_VPAD_LEFT, WPM_LEFT) | WPM_C(h, WPRT_VPAD_RIGHT, WPM_RIGHT) |
	       WPM_C(h, WPRT_VPAD_PLUS, WPM_PLUS) | WPM_C(h, WPRT_VPAD_MINUS, WPM_MINUS);
}

static inline unsigned wpm_ctl_pro(unsigned h)
{
	return WPM_C(h, WPRT_PRO_A, WPM_A) | WPM_C(h, WPRT_PRO_B, WPM_B) |
	       WPM_C(h, WPRT_PRO_X, WPM_X) | WPM_C(h, WPRT_PRO_Y, WPM_Y) |
	       WPM_C(h, WPRT_PRO_L, WPM_L) | WPM_C(h, WPRT_PRO_R, WPM_R) |
	       WPM_C(h, WPRT_PRO_ZL, WPM_ZL) | WPM_C(h, WPRT_PRO_ZR, WPM_ZR) |
	       WPM_C(h, WPRT_PRO_STICK_L, WPM_L3) | WPM_C(h, WPRT_PRO_STICK_R, WPM_R3) |
	       WPM_C(h, WPRT_PRO_UP, WPM_UP) | WPM_C(h, WPRT_PRO_DOWN, WPM_DOWN) |
	       WPM_C(h, WPRT_PRO_LEFT, WPM_LEFT) | WPM_C(h, WPRT_PRO_RIGHT, WPM_RIGHT) |
	       WPM_C(h, WPRT_PRO_PLUS, WPM_PLUS) | WPM_C(h, WPRT_PRO_MINUS, WPM_MINUS);
}

static inline unsigned wpm_ctl_classic(unsigned h)
{
	return WPM_C(h, WPRT_CL_A, WPM_A) | WPM_C(h, WPRT_CL_B, WPM_B) |
	       WPM_C(h, WPRT_CL_X, WPM_X) | WPM_C(h, WPRT_CL_Y, WPM_Y) |
	       WPM_C(h, WPRT_CL_L, WPM_L) | WPM_C(h, WPRT_CL_R, WPM_R) |
	       WPM_C(h, WPRT_CL_ZL, WPM_ZL) | WPM_C(h, WPRT_CL_ZR, WPM_ZR) |
	       WPM_C(h, WPRT_CL_UP, WPM_UP) | WPM_C(h, WPRT_CL_DOWN, WPM_DOWN) |
	       WPM_C(h, WPRT_CL_LEFT, WPM_LEFT) | WPM_C(h, WPRT_CL_RIGHT, WPM_RIGHT) |
	       WPM_C(h, WPRT_CL_PLUS, WPM_PLUS) | WPM_C(h, WPRT_CL_MINUS, WPM_MINUS);
}
#undef WPM_C

static inline void wpm_fill_lut(wpm_table *t, const uint16_t ctl[WPM_NCTL])
{
	for (int half = 0; half < 2; half++)
		for (int b = 0; b < 256; b++) {
			unsigned m = 0;
			for (int k = 0; k < 8; k++)
				if (b & (1 << k)) m |= wpm_mask(ctl[half * 8 + k]);
			t->lut[half][b] = (uint16_t)m;
		}
}

static inline void wpm_default(wpm_table *t)
{
	uint16_t ctl[WPM_NCTL];
	memset(t, 0, sizeof *t);
	for (int c = 0; c < WPM_NCTL; c++) ctl[c] = wpm_default_target[c];
	wpm_fill_lut(t, ctl);
	for (int s = 0; s < 1; s++) {
		t->stick[s].use = 1;
		t->stick[s].on = t->stick[s].off = 16384 / 32768.0f;
		for (int d = 0; d < 4; d++) t->stick[s].psx[d] = (uint16_t)wpm_mask(wpm_default_stick[d]);
	}
	t->stick[1].on = t->stick[1].off = 16384 / 32768.0f;
	t->identity = 1;
}

static inline int wpm_equal(const wpm_table *a, const wpm_table *b)
{
	if (memcmp(a->lut, b->lut, sizeof a->lut)) return 0;
	for (int s = 0; s < 2; s++) {
		const wpm_stick *x = &a->stick[s], *y = &b->stick[s];
		if (x->use != y->use) return 0;
		if (!x->use) continue;
		if (x->radial != y->radial || x->on != y->on || x->off != y->off ||
		    memcmp(x->psx, y->psx, sizeof x->psx)) return 0;
	}
	return 1;
}

static inline int wpm_compile(const WuiPadPlayer *p, wpm_table *t)
{
	uint16_t ctl[WPM_NCTL];
	wpm_table d;
	int binds = 0;
	memset(t, 0, sizeof *t);
	for (int c = 0; c < WPM_NCTL; c++) {
		ctl[c] = p->ctl[c].target <= WPM_TARGETS ? p->ctl[c].target : 0;
		if (ctl[c]) binds++;
	}
	wpm_fill_lut(t, ctl);
	for (int s = 0; s < 2; s++) {
		const WuiStick *st = &p->stick[s];
		wpm_stick *o = &t->stick[s];
		unsigned thr = st->threshold < 1 ? 1 : st->threshold > 32766 ? 32766 : st->threshold;
		unsigned hys = st->hysteresis < thr ? st->hysteresis : thr - 1;
		o->on = thr / 32768.0f;
		o->off = (thr - hys) / 32768.0f;
		if (st->use != WUI_SU_FOUR) continue;
		o->use = 1;
		o->radial = st->fourShape ? 1 : 0;
		for (int k = 0; k < 4; k++) {
			unsigned id = st->four[k].target <= WPM_TARGETS ? st->four[k].target : 0;
			o->psx[k] = (uint16_t)wpm_mask(id);
			if (id) binds++;
		}
	}
	wpm_default(&d);
	t->identity = (uint8_t)wpm_equal(t, &d);
	return binds;
}

static inline unsigned wpm_apply(const wpm_table *t, unsigned ctl, const float stk[2][2], uint8_t held[2])
{
	unsigned m = t->lut[0][ctl & 255u] | t->lut[1][(ctl >> 8) & 255u];
	for (int s = 0; s < 2; s++) {
		const wpm_stick *st = &t->stick[s];
		float x = stk[s][0], y = stk[s][1];
		uint8_t h = held[s], bits = 0;
		if (!st->use) { held[s] = 0; continue; }
		float lim[4];
		for (int d = 0; d < 4; d++) lim[d] = (h & (1 << d)) ? st->off : st->on;
		if (!st->radial) {
			if (y > lim[0]) bits |= 1;
			if (-y > lim[1]) bits |= 2;
			if (-x > lim[2]) bits |= 4;
			if (x > lim[3]) bits |= 8;
		} else {
			long xi = lrintf(x * 32768.0f), yi = -lrintf(y * 32768.0f);
			if (xi > 32767) xi = 32767;
			if (xi < -32768) xi = -32768;
			if (yi > 32767) yi = 32767;
			if (yi < -32768) yi = -32768;
			int64_t m2 = (int64_t)xi * xi + (int64_t)yi * yi;
			if (m2) {
				double ang = atan2(-(double)yi, (double)xi) * 57.29577951;
				uint8_t cand = 0;
				if (ang > 22.5 && ang < 157.5) cand |= 1;
				if (ang < -22.5 && ang > -157.5) cand |= 2;
				if (ang > 112.5 || ang < -112.5) cand |= 4;
				if (ang > -67.5 && ang < 67.5) cand |= 8;
				for (int d = 0; d < 4; d++) {
					long l = lrintf(lim[d] * 32768.0f);
					if ((cand & (1 << d)) && m2 > (int64_t)l * l) bits |= (uint8_t)(1 << d);
				}
			}
		}
		held[s] = bits;
		for (int d = 0; d < 4; d++)
			if (bits & (1 << d)) m |= st->psx[d];
	}
	return ~m & 0xffffu;
}

static inline unsigned wpm_ctl_of_psx(unsigned psxMask)
{
	unsigned c = 0;
	for (int k = 0; k < WPM_NCTL; k++)
		if (psxMask & wpm_mask(wpm_default_target[k])) c |= 1u << k;
	return c;
}

static inline unsigned wpm_game_word(const wpm_table *t, unsigned ctl, unsigned wu,
                                     const float stk[2][2], uint8_t held[2],
                                     unsigned drop, unsigned ap)
{
	unsigned w = wpm_apply(t, (ctl | wu) & ~wpm_ctl_of_psx(drop), stk, held);
	return w & ~(ap & ~drop) & 0xffffu;
}

static inline int wpm_ctl_by_name(const char *s)
{
	static const char *const n[WPM_NCTL] = { "a", "b", "x", "y", "l", "r", "zl", "zr", "l3", "r3",
	                                         "up", "down", "left", "right", "plus", "minus" };
	if (!s) return -1;
	for (int k = 0; k < WPM_NCTL; k++)
		if (!strcmp(s, n[k])) return k;
	return -1;
}

static inline int wpm_wu_prefix(const char *s, const char **name)
{
	if (s[0] == 'w' && s[1] == 'u' && s[2] == ':') { *name = s + 3; return 1; }
	*name = s;
	return 0;
}

static inline char *wpm_tap_hold_colon(char *tok)
{
	char *c = strrchr(tok, ':'), *p;
	if (!c || !c[1]) return 0;
	for (p = c + 1; *p; p++)
		if (*p < '0' || *p > '9') return 0;
	return c;
}
static inline int wpm_tap_is_gap(const char *tok)
{
	return (tok[0] == 'w' || tok[0] == 'W') && !(tok[1] == 'u' && tok[2] == ':');
}

#endif
