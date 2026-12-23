/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_CTR_H
#define WIIU_CTR_H

#ifdef __cplusplus
extern "C" {
#endif

enum wiiu_phase {
	WS_PH_IDLE, WS_PH_CPU, WS_PH_GPU, WS_PH_SPU, WS_PH_CD,
	WS_PH_DMA, WS_PH_VOUT, WS_PH_IRQ, WS_PH_IO,
	WS_PH_N
};

typedef struct {
	unsigned long long ticks;
	unsigned long n;
} ws_ctr;

typedef struct {
	ws_ctr c[WS_PH_N];
	int cur;
	int opened;
	unsigned long long open;
} ws_phset;

void ws_ph_start(ws_phset *s, int ph, unsigned long long now);
void ws_ph_switch(ws_phset *s, int ph, unsigned long long now);
void ws_ph_close(ws_phset *s, unsigned long long now);
void ws_ph_hit(ws_phset *s, int ph);

unsigned long long ws_ph_snapshot(ws_phset *s, const ws_phset *prev,
				  unsigned int pct[WS_PH_N]);

extern const char *const ws_ph_name[WS_PH_N];

#ifdef __cplusplus
}
#endif
#endif
