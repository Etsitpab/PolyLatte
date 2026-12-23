/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_X10_H
#define GX2_X10_H
#include <stdint.h>
typedef struct {
	int on, force;
	int armed, job_arm;
	uint32_t streams, arms, unarmed, miss;
} gx2_x10_t;
static inline int gx2_x10_scan(const GX2Op *ops, int n, int nocmk)
{
	if (nocmk) return -1;
	for (int i = 0; i < n; i++)
		if (ops[i].kind == 0 && (ops[i].mflags & 5u)) return i;
	return -1;
}
static inline int gx2_x10_armed_eff(const gx2_x10_t *s, int marshal) { return s->armed || (marshal && s->job_arm); }
static inline int gx2_x10_rt2(const gx2_x10_t *s, int mskp, int marshal)
{ return mskp > 0 && (!s->on || gx2_x10_armed_eff(s, marshal)); }
static inline int gx2_x10_stream(gx2_x10_t *s, int mskp, int marshal, int first)
{
	if (mskp <= 0 || !s->on || gx2_x10_armed_eff(s, marshal)) return 0;
	s->streams++;
	if (first < 0 && !s->force) { s->unarmed++; return 0; }
	if (marshal) s->job_arm = 1; else s->armed = 1;
	s->arms++;
	return 1;
}
static inline void gx2_x10_miss(gx2_x10_t *s, int mskp, int marshal, int nocmk, const GX2Op *op)
{
	if (s->on && mskp > 0 && !nocmk && op->kind == 0 && (op->mflags & 5u) && !gx2_x10_armed_eff(s, marshal)) s->miss++;
}
static inline void gx2_x10_drain(gx2_x10_t *s, int failed)
{
	if (s->job_arm && !failed) s->armed = 1;
	s->job_arm = 0;
}
#endif
