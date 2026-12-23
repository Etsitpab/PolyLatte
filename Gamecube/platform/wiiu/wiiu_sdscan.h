/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_SDSCAN_H
#define WIIU_SDSCAN_H

typedef struct {
	int old;
	int loaded;
	int failed;
	volatile int req;
	unsigned gen;
	unsigned applied_gen;
	unsigned boot_loads;
	unsigned reloads;
	unsigned skipped_ticks;
	unsigned heavy_ticks;
} ws_sdscan;

static inline int ws_sdscan_want_refresh(ws_sdscan *s)
{
	s->heavy_ticks++;
	if (!s->old && s->failed) { s->skipped_ticks++; return 0; }
	if (s->old || !s->loaded || s->req) {
		s->req = 0;
		return 1;
	}
	s->skipped_ticks++;
	return 0;
}

static inline void ws_sdscan_did_refresh(ws_sdscan *s, int ok)
{
	if (!ok) { if (!s->loaded) s->failed = 1; return; }
	if (!s->loaded) { s->loaded = 1; s->boot_loads++; }
	else s->reloads++;
	s->gen++;
}

static inline int ws_sdscan_apply_due(ws_sdscan *s)
{
	if (s->old || s->failed) return 1;
	if (s->applied_gen == s->gen) return 0;
	s->applied_gen = s->gen;
	return 1;
}

static inline void ws_sdscan_request(ws_sdscan *s) { s->req = 1; }

#endif
