/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_RTS1_H
#define GX2_RTS1_H
enum { RTS1_VALID = 0, RTS1_OVF = 1, RTS1_VCAP = 2, RTS1_NONRECT = 3 };
#define RTS1_MAX 64
#define RTS1_MNON 4
typedef struct { int n, why; struct { int r[4]; unsigned char op; } e[RTS1_MAX]; } rts1_t;
static inline void rts1_clear(rts1_t *L) { L->n = 0; L->why = RTS1_VALID; }
static inline void rts1_invalidate(rts1_t *L, int why) { if (!L->why) L->why = why; }
static inline void rts1_push(rts1_t *L, const int *w, int op, int maintained, int part, int rect_ok)
{
	if (L->why) return;
	if (!maintained || !rect_ok) { L->why = RTS1_NONRECT; return; }
	if (part) { L->why = RTS1_VCAP; return; }
	if (L->n >= RTS1_MAX) { L->why = RTS1_OVF; return; }
	for (int k = 0; k < 4; k++) L->e[L->n].r[k] = w[k];
	L->e[L->n].op = (unsigned char)op; L->n++;
}
static inline int rts1_meet(const int *a, int m, const int *d)
{
	return a[0] - m < d[2] && a[2] + m > d[0] && a[1] - m < d[3] && a[3] + m > d[1];
}
static inline int rts1_hit(const rts1_t *L, const int *d, int mop)
{
	for (int i = L->n - 1; i >= 0; i--)
		if (rts1_meet(L->e[i].r, L->e[i].op ? mop : RTS1_MNON, d)) return 1;
	return 0;
}
#endif
