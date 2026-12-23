/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "wiiu_ctr.h"

const char *const ws_ph_name[WS_PH_N] = {
	"idle", "cpu", "gpu", "spu", "cd", "dma", "vout", "irq", "io",
};

void ws_ph_start(ws_phset *s, int ph, unsigned long long now)
{
	s->cur = ph;
	s->open = now;
	s->opened = 1;
}

void ws_ph_switch(ws_phset *s, int ph, unsigned long long now)
{
	if (s->opened && now > s->open)
		s->c[s->cur].ticks += now - s->open;
	s->c[s->cur].n++;
	s->cur = ph;
	s->open = now;
	s->opened = 1;
}

void ws_ph_close(ws_phset *s, unsigned long long now)
{
	ws_ph_switch(s, WS_PH_IDLE, now);
}

void ws_ph_hit(ws_phset *s, int ph)
{
	s->c[ph].n++;
}

unsigned long long ws_ph_snapshot(ws_phset *s, const ws_phset *prev,
				  unsigned int pct[WS_PH_N])
{
	unsigned long long d[WS_PH_N], wall = 0;
	for (int i = 0; i < WS_PH_N; i++) {
		d[i] = s->c[i].ticks - prev->c[i].ticks;
		wall += d[i];
	}
	for (int i = 0; i < WS_PH_N; i++) {
		pct[i] = wall ? (unsigned)(d[i] * 100 / wall) : 0;
		((ws_ctr *)prev)[i].ticks = s->c[i].ticks;
		((ws_ctr *)prev)[i].n = s->c[i].n;
	}
	return wall;
}
