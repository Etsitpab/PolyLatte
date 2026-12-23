/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_PADROUTE_H
#define WIIU_PADROUTE_H

#include <stdio.h>
#include <string.h>
#include "wiiu_padseat_api.h"

#define WPRT_VPAD_R       0x0010u
#define WPRT_VPAD_L       0x0020u
#define WPRT_VPAD_ZR      0x0040u
#define WPRT_VPAD_ZL      0x0080u
#define WPRT_VPAD_DOWN    0x0100u
#define WPRT_VPAD_UP      0x0200u
#define WPRT_VPAD_RIGHT   0x0400u
#define WPRT_VPAD_LEFT    0x0800u
#define WPRT_VPAD_Y       0x1000u
#define WPRT_VPAD_X       0x2000u
#define WPRT_VPAD_B       0x4000u
#define WPRT_VPAD_A       0x8000u
#define WPRT_VPAD_MINUS   0x0004u
#define WPRT_VPAD_PLUS    0x0008u
#define WPRT_VPAD_STICK_R 0x00020000u
#define WPRT_VPAD_STICK_L 0x00040000u

#define WPRT_PRO_UP       0x00000001u
#define WPRT_PRO_LEFT     0x00000002u
#define WPRT_PRO_ZR       0x00000004u
#define WPRT_PRO_X        0x00000008u
#define WPRT_PRO_A        0x00000010u
#define WPRT_PRO_Y        0x00000020u
#define WPRT_PRO_B        0x00000040u
#define WPRT_PRO_ZL       0x00000080u
#define WPRT_PRO_R        0x00000200u
#define WPRT_PRO_PLUS     0x00000400u
#define WPRT_PRO_MINUS    0x00001000u
#define WPRT_PRO_L        0x00002000u
#define WPRT_PRO_DOWN     0x00004000u
#define WPRT_PRO_RIGHT    0x00008000u
#define WPRT_PRO_STICK_R  0x00010000u
#define WPRT_PRO_STICK_L  0x00020000u

#define WPRT_CL_UP        0x00000001u
#define WPRT_CL_LEFT      0x00000002u
#define WPRT_CL_ZR        0x00000004u
#define WPRT_CL_X         0x00000008u
#define WPRT_CL_A         0x00000010u
#define WPRT_CL_Y         0x00000020u
#define WPRT_CL_B         0x00000040u
#define WPRT_CL_ZL        0x00000080u
#define WPRT_CL_R         0x00000200u
#define WPRT_CL_PLUS      0x00000400u
#define WPRT_CL_MINUS     0x00001000u
#define WPRT_CL_L         0x00002000u
#define WPRT_CL_DOWN      0x00004000u
#define WPRT_CL_RIGHT     0x00008000u

#define WPRT_SELECT   0x0001u
#define WPRT_L3       0x0002u
#define WPRT_R3       0x0004u
#define WPRT_START    0x0008u
#define WPRT_UP       0x0010u
#define WPRT_RIGHT    0x0020u
#define WPRT_DOWN     0x0040u
#define WPRT_LEFT     0x0080u
#define WPRT_L2       0x0100u
#define WPRT_R2       0x0200u
#define WPRT_L1       0x0400u
#define WPRT_R1       0x0800u
#define WPRT_TRIANGLE 0x1000u
#define WPRT_CIRCLE   0x2000u
#define WPRT_CROSS    0x4000u
#define WPRT_SQUARE   0x8000u

#define WPRT_B(h, bit, psx) (((h) & (bit)) ? (psx) : 0u)

static int wprt_vpad_hw __attribute__((unused));
static inline unsigned wprt_vpad_h(unsigned hold)
{
	if (wprt_vpad_hw) return hold & 0x0007ffffu;
	return (hold & 0xffffu) | (hold >> 16);
}

static inline unsigned wprt_dec_vpad(unsigned hold, float lx, float ly)
{
	unsigned h = wprt_vpad_h(hold);
	unsigned m =
	    WPRT_B(h, WPRT_VPAD_MINUS,   WPRT_SELECT) |
	    WPRT_B(h, WPRT_VPAD_STICK_L, WPRT_L3) |
	    WPRT_B(h, WPRT_VPAD_STICK_R, WPRT_R3) |
	    WPRT_B(h, WPRT_VPAD_PLUS,    WPRT_START) |
	    (((h & WPRT_VPAD_UP)    || ly >  0.5f) ? WPRT_UP    : 0u) |
	    (((h & WPRT_VPAD_RIGHT) || lx >  0.5f) ? WPRT_RIGHT : 0u) |
	    (((h & WPRT_VPAD_DOWN)  || ly < -0.5f) ? WPRT_DOWN  : 0u) |
	    (((h & WPRT_VPAD_LEFT)  || lx < -0.5f) ? WPRT_LEFT  : 0u) |
	    WPRT_B(h, WPRT_VPAD_ZL, WPRT_L2) |
	    WPRT_B(h, WPRT_VPAD_ZR, WPRT_R2) |
	    WPRT_B(h, WPRT_VPAD_L,  WPRT_L1) |
	    WPRT_B(h, WPRT_VPAD_R,  WPRT_R1) |
	    WPRT_B(h, WPRT_VPAD_X,  WPRT_TRIANGLE) |
	    WPRT_B(h, WPRT_VPAD_A,  WPRT_CIRCLE) |
	    WPRT_B(h, WPRT_VPAD_B,  WPRT_CROSS) |
	    WPRT_B(h, WPRT_VPAD_Y,  WPRT_SQUARE);
	return ~m & 0xffffu;
}

static inline unsigned wprt_dec_pro(unsigned h, float lx, float ly)
{
	unsigned m =
	    WPRT_B(h, WPRT_PRO_MINUS,   WPRT_SELECT) |
	    WPRT_B(h, WPRT_PRO_STICK_L, WPRT_L3) |
	    WPRT_B(h, WPRT_PRO_STICK_R, WPRT_R3) |
	    WPRT_B(h, WPRT_PRO_PLUS,    WPRT_START) |
	    (((h & WPRT_PRO_UP)    || ly >  0.5f) ? WPRT_UP    : 0u) |
	    (((h & WPRT_PRO_RIGHT) || lx >  0.5f) ? WPRT_RIGHT : 0u) |
	    (((h & WPRT_PRO_DOWN)  || ly < -0.5f) ? WPRT_DOWN  : 0u) |
	    (((h & WPRT_PRO_LEFT)  || lx < -0.5f) ? WPRT_LEFT  : 0u) |
	    WPRT_B(h, WPRT_PRO_ZL, WPRT_L2) |
	    WPRT_B(h, WPRT_PRO_ZR, WPRT_R2) |
	    WPRT_B(h, WPRT_PRO_L,  WPRT_L1) |
	    WPRT_B(h, WPRT_PRO_R,  WPRT_R1) |
	    WPRT_B(h, WPRT_PRO_X,  WPRT_TRIANGLE) |
	    WPRT_B(h, WPRT_PRO_A,  WPRT_CIRCLE) |
	    WPRT_B(h, WPRT_PRO_B,  WPRT_CROSS) |
	    WPRT_B(h, WPRT_PRO_Y,  WPRT_SQUARE);
	return ~m & 0xffffu;
}

static inline unsigned wprt_dec_classic(unsigned h, float lx, float ly)
{
	unsigned m =
	    WPRT_B(h, WPRT_CL_MINUS, WPRT_SELECT) |
	    WPRT_B(h, WPRT_CL_PLUS,  WPRT_START) |
	    (((h & WPRT_CL_UP)    || ly >  0.5f) ? WPRT_UP    : 0u) |
	    (((h & WPRT_CL_RIGHT) || lx >  0.5f) ? WPRT_RIGHT : 0u) |
	    (((h & WPRT_CL_DOWN)  || ly < -0.5f) ? WPRT_DOWN  : 0u) |
	    (((h & WPRT_CL_LEFT)  || lx < -0.5f) ? WPRT_LEFT  : 0u) |
	    WPRT_B(h, WPRT_CL_ZL, WPRT_L2) |
	    WPRT_B(h, WPRT_CL_ZR, WPRT_R2) |
	    WPRT_B(h, WPRT_CL_L,  WPRT_L1) |
	    WPRT_B(h, WPRT_CL_R,  WPRT_R1) |
	    WPRT_B(h, WPRT_CL_X,  WPRT_TRIANGLE) |
	    WPRT_B(h, WPRT_CL_A,  WPRT_CIRCLE) |
	    WPRT_B(h, WPRT_CL_B,  WPRT_CROSS) |
	    WPRT_B(h, WPRT_CL_Y,  WPRT_SQUARE);
	return ~m & 0xffffu;
}

typedef struct {
	unsigned char code;
	unsigned char ok;
} wprt_dev;

typedef struct {
	unsigned char n1;
	unsigned char d1[WIIU_PAD_MAXDEV];
	unsigned char d2;
	unsigned char p2_plug;
} wprt_route;

static inline int wprt_has(const wprt_dev *dev, int n, unsigned char code)
{
	int i;
	for (i = 0; i < n; i++) if (dev[i].code == code) return 1;
	return 0;
}

static inline void wprt_route_seats(const wprt_dev *dev, int n,
                                    unsigned char s1, unsigned char s2,
                                    wprt_route *r)
{
	int i;
	memset(r, 0, sizeof *r);
	if (s2 == WPS_AUTO) s2 = WPS_NONE;
	if (s2 != WPS_NONE) {
		r->p2_plug = 1;
		if (wprt_has(dev, n, s2)) r->d2 = s2;
	}
	if (s1 == WPS_NONE) s1 = WPS_AUTO;
	if (s1 == WPS_AUTO) {
		int pro = 0;
		for (i = 0; i < n; i++) {
			unsigned char c = dev[i].code;
			if (c == r->d2 && c) continue;
			if (WPS_KIND(c) == WPK_GAMEPAD) r->d1[r->n1++] = c;
			else if (WPS_KIND(c) == WPK_PRO && !pro && dev[i].ok) {
				pro = 1; r->d1[r->n1++] = c;
			}
		}
		return;
	}
	if (s1 != s2 && wprt_has(dev, n, s1)) { r->d1[r->n1++] = s1; return; }
	for (i = 0; i < n; i++) {
		if (dev[i].code == r->d2 && r->d2) continue;
		r->d1[r->n1++] = dev[i].code;
		return;
	}
}

#define WPRT_GRACE 60
typedef struct {
	unsigned last;
	int ever, miss, absent;
} wprt_pl;

static inline int wprt_p2_step(wprt_pl *p, int state, unsigned fresh,
                               int test_drive, unsigned *word)
{
	if (state == 1) {
		p->last = fresh; p->ever = 1; p->miss = 0; p->absent = 0;
		*word = fresh;
		return 1;
	}
	if (state == 2 && p->miss < WPRT_GRACE) {
		p->miss++;
		*word = p->last;
		return 1;
	}
	if (!p->ever && test_drive) { *word = 0xffffu; return 1; }
	if (p->absent < WPRT_GRACE) {
		p->absent++;
		*word = 0xffffu;
		return 1;
	}
	return 0;
}

static inline unsigned char wprt_parse_seat(const char *s, int player)
{
	unsigned char dflt = player == 2 ? WPS_NONE : WPS_AUTO;
	if (!s) return dflt;
	if (!strcmp(s, "gamepad")) return WPS_CODE(WPK_GAMEPAD, 0);
	if (!strncmp(s, "pro", 3) && s[3] >= '1' && s[3] <= '4' && !s[4])
		return WPS_CODE(WPK_PRO, s[3] - '1');
	if (!strncmp(s, "classic", 7) && s[7] >= '1' && s[7] <= '4' && !s[8])
		return WPS_CODE(WPK_CLASSIC, s[7] - '1');
	return dflt;
}

static inline const char *wprt_seat_word(unsigned char code, char *buf)
{
	if (code == WPS_AUTO) return "auto";
	if (code == WPS_NONE) return "none";
	if (WPS_KIND(code) == WPK_GAMEPAD) return "gamepad";
	if (WPS_KIND(code) == WPK_PRO && WPS_CHAN(code) < 4) {
		memcpy(buf, "pro1", 5); buf[3] = (char)('1' + WPS_CHAN(code)); return buf; }
	if (WPS_KIND(code) == WPK_CLASSIC && WPS_CHAN(code) < 4) {
		memcpy(buf, "classic1", 9); buf[7] = (char)('1' + WPS_CHAN(code)); return buf; }
	return "auto";
}

static inline void wprt_parse_seats_file(const char *t, unsigned char *p1, unsigned char *p2)
{
	char w[12];
	const char *k;
	*p1 = WPS_AUTO; *p2 = WPS_NONE;
	if (!t) return;
	for (int pl = 1; pl <= 2; pl++) {
		k = strstr(t, pl == 1 ? "p1=" : "p2=");
		if (!k) continue;
		k += 3;
		int n = 0;
		while (n < 11 && k[n] && k[n] != ' ' && k[n] != '\n' && k[n] != '\r' && k[n] != '\t') { w[n] = k[n]; n++; }
		w[n] = 0;
		if (pl == 1) *p1 = wprt_parse_seat(w, 1); else *p2 = wprt_parse_seat(w, 2);
	}
	if (*p1 == *p2 && *p2 != WPS_NONE) *p1 = WPS_AUTO;
}

#define WPRT_STEM_MAX 31
static inline int wprt_stem_ok(const char *s)
{
	size_t n = 0;
	for (; s[n]; n++) {
		char c = s[n];
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return 0;
	}
	return n >= 1 && n <= WPRT_STEM_MAX;
}

static inline void wprt_parse_seats_layouts(const char *t, char *l1, char *l2)
{
	l1[0] = l2[0] = 0;
	if (!t) return;
	for (int pl = 1; pl <= 2; pl++) {
		char w[WPRT_STEM_MAX + 2];
		const char *k = strstr(t, pl == 1 ? "l1=" : "l2=");
		int n = 0;
		if (!k) continue;
		k += 3;
		while (n < WPRT_STEM_MAX + 1 && k[n] && k[n] != ' ' && k[n] != '\n' && k[n] != '\r' && k[n] != '\t') { w[n] = k[n]; n++; }
		w[n] = 0;
		if (wprt_stem_ok(w)) memcpy(pl == 1 ? l1 : l2, w, (size_t)n + 1);
	}
}

static inline int wprt_seats_text(char *buf, size_t n, unsigned char s1, unsigned char s2,
                                  const char *l1, const char *l2)
{
	char b1[10], b2[10];
	int k = snprintf(buf, n, "p1=%s p2=%s", wprt_seat_word(s1, b1), wprt_seat_word(s2, b2));
	if (k < 0 || (size_t)k >= n) return -1;
	if (l1 && l1[0]) k += snprintf(buf + k, n - (size_t)k, " l1=%s", l1);
	if (k >= 0 && (size_t)k < n && l2 && l2[0]) k += snprintf(buf + k, n - (size_t)k, " l2=%s", l2);
	if (k < 0 || (size_t)k + 2 > n) return -1;
	buf[k++] = '\n';
	buf[k] = 0;
	return k;
}

static inline const char *wprt_seat_name(unsigned char code)
{
	static const char *const pro[4] = { "Pro Controller 1", "Pro Controller 2",
	                                    "Pro Controller 3", "Pro Controller 4" };
	static const char *const cl[4] = { "Classic Controller 1", "Classic Controller 2",
	                                   "Classic Controller 3", "Classic Controller 4" };
	if (code == WPS_AUTO) return "Auto (all controllers)";
	if (code == WPS_NONE) return "None";
	if (WPS_KIND(code) == WPK_GAMEPAD) return "GamePad";
	if (WPS_KIND(code) == WPK_PRO && WPS_CHAN(code) < 4) return pro[WPS_CHAN(code)];
	if (WPS_KIND(code) == WPK_CLASSIC && WPS_CHAN(code) < 4) return cl[WPS_CHAN(code)];
	return "?";
}

static inline void wprt_request(unsigned char *s, int player, unsigned char code)
{
	int me = player == 2, other = !me;
	if (player == 1 && code == WPS_NONE) code = WPS_AUTO;
	if (player == 2 && code == WPS_AUTO) code = WPS_NONE;
	s[me] = code;
	if (code != WPS_AUTO && code != WPS_NONE && s[other] == code)
		s[other] = other ? WPS_NONE : WPS_AUTO;
}

static inline char *wprt_p2_prefix(char *s, int *p2)
{
	if (s[0] == 'p' && s[1] == '2' && s[2] == ':') { *p2 = 1; return s + 3; }
	*p2 = 0;
	return s;
}

#endif
