/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_MENU_DEBOUNCE_H
#define WIIU_MENU_DEBOUNCE_H

#include <stdint.h>

#define WIIU_MENU_REARM_MS 700
#define WIIU_MENU_COOLDOWN_MS 1500

typedef struct {
	int      armed;
	uint64_t free_since;
	uint64_t last_fire;
	uint32_t rearm_ms, cooldown_ms;
} wiiu_menu_combo;

static inline int wiiu_menu_combo_tick(wiiu_menu_combo *c,
                                       uint16_t btn, uint16_t mask,
                                       uint64_t now_ms)
{
	if ((btn & mask) == mask) {
		if (!c->free_since) c->free_since = now_ms ? now_ms : 1;
		else if (now_ms - c->free_since >=
			 (c->rearm_ms ? c->rearm_ms : WIIU_MENU_REARM_MS)) c->armed = 1;
		return 0;
	}
	c->free_since = 0;
	if ((btn & mask) == 0 && c->armed &&
	    (!c->last_fire || now_ms - c->last_fire >=
	     (c->cooldown_ms ? c->cooldown_ms : WIIU_MENU_COOLDOWN_MS))) {
		c->armed = 0;
		c->last_fire = now_ms;
		return 1;
	}
	return 0;
}

#endif
