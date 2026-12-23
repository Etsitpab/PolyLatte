/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include "wui_api.h"
#include <stdint.h>
#include <stddef.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

struct WuiStick;

enum WuiTargetKind {
	WUI_TK_BUTTON  = 1,
	WUI_TK_AXIS    = 2,
	WUI_TK_POINTER = 3
};

typedef struct WuiTarget {
	uint16_t    id;
	uint8_t     kind;
	uint8_t     group;
	const char *name;
	const char *label;
} WuiTarget;

const WuiTarget *wui_host_targets(int *count);
const char      *wui_host_target_group(int group);

int wui_host_pad_alias(const char *word, char *out, size_t n);
enum WuiAliasContext { WUI_ALIAS_STICK = 0, WUI_ALIAS_DPAD = 1 };
bool wui_host_pad_unalias(const char *v2value, int context, char *out, size_t n);

void wui_host_pad_stick_defaults(struct WuiStick *s);

uint32_t wui_host_reserved_controls(uint8_t device);

const WuiTarget *wui_target_by_id(uint16_t id);
const WuiTarget *wui_target_by_name(const char *name);

#ifdef __cplusplus
}
#endif
