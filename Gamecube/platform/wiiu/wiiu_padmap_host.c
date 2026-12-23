/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdio.h>
#include <string.h>
#include "wui_targets.h"
#include "wui_pad.h"
#include "wiiu_padmap_host.h"

extern void SysPrintf(const char *fmt, ...);

static const WuiTarget kPsx[WPM_HOST_TARGETS] = {
	{  1, WUI_TK_BUTTON, 0, "psx:select",   "Select" },
	{  2, WUI_TK_BUTTON, 0, "psx:l3",       "L3" },
	{  3, WUI_TK_BUTTON, 0, "psx:r3",       "R3" },
	{  4, WUI_TK_BUTTON, 0, "psx:start",    "Start" },
	{  5, WUI_TK_BUTTON, 0, "psx:up",       "Up" },
	{  6, WUI_TK_BUTTON, 0, "psx:right",    "Right" },
	{  7, WUI_TK_BUTTON, 0, "psx:down",     "Down" },
	{  8, WUI_TK_BUTTON, 0, "psx:left",     "Left" },
	{  9, WUI_TK_BUTTON, 0, "psx:l2",       "L2" },
	{ 10, WUI_TK_BUTTON, 0, "psx:r2",       "R2" },
	{ 11, WUI_TK_BUTTON, 0, "psx:l1",       "L1" },
	{ 12, WUI_TK_BUTTON, 0, "psx:r1",       "R1" },
	{ 13, WUI_TK_BUTTON, 0, "psx:triangle", "Triangle" },
	{ 14, WUI_TK_BUTTON, 0, "psx:circle",   "Circle" },
	{ 15, WUI_TK_BUTTON, 0, "psx:cross",    "Cross" },
	{ 16, WUI_TK_BUTTON, 0, "psx:square",   "Square" },
};

const WuiTarget *wui_host_targets(int *count)
{
	if (count) *count = WPM_HOST_TARGETS;
	return kPsx;
}
const char *wui_host_target_group(int group) { (void)group; return "PlayStation"; }
int wui_host_pad_alias(const char *word, char *out, size_t n) { (void)word; (void)out; (void)n; return 0; }
bool wui_host_pad_unalias(const char *v2value, int context, char *out, size_t n)
{
	(void)v2value; (void)context; (void)out; (void)n;
	return false;
}
void wui_host_pad_stick_defaults(struct WuiStick *s)
{
	s->threshold = 16384;
	s->hysteresis = 0;
	s->deadzone = 0;
	s->fourShape = 0;
}
uint32_t wui_host_reserved_controls(uint8_t device) { (void)device; return 0; }
void wui_host_log(const char *line) { SysPrintf("[wui] %s\n", line); }

const char wpm_default_text[] =
	"name = Default\n"
	"lstick = four:psx:up,psx:down,psx:left,psx:right\n"
	"dpad = four:psx:up,psx:down,psx:left,psx:right\n"
	"a = psx:circle\n"
	"b = psx:cross\n"
	"x = psx:triangle\n"
	"y = psx:square\n"
	"l = psx:l1\n"
	"r = psx:r1\n"
	"zl = psx:l2\n"
	"zr = psx:r2\n"
	"l3 = psx:l3\n"
	"r3 = psx:r3\n"
	"plus = psx:start\n"
	"minus = psx:select\n";
