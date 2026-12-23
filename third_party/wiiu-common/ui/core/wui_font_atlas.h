/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdint.h>

struct OskGlyph {
	uint16_t ofs;
	uint8_t  w, h;
	int8_t   xoff;
	int8_t   yoff;
	uint8_t  advance;
};

struct OskKern {
	uint16_t pair;
	int8_t   delta;
};

enum OskIconId {
	OSKICON_BKSP = 0,
	OSKICON_ENTER,
	OSKICON_SHIFT,
	OSKICON_TAB,
	OSKICON_LEFT,
	OSKICON_UP,
	OSKICON_RIGHT,
	OSKICON_DOWN,
	OSKICON_PREV,
	OSKICON_NEXT,
	OSKICON_COUNT
};
#define OSK_ICON_COUNT 10

extern const OskGlyph osk_font16_glyphs[95];
extern const OskGlyph osk_font16_icons[10];
extern const uint8_t  osk_font16_bitmap[10022];
extern const OskKern  osk_font16_kern[];
#define OSK_FONT16_KERN_COUNT 0
#define OSK_FONT16_HEIGHT 16

extern const OskGlyph osk_font24_glyphs[95];
extern const OskGlyph osk_font24_icons[10];
extern const uint8_t  osk_font24_bitmap[21159];
extern const OskKern  osk_font24_kern[];
#define OSK_FONT24_KERN_COUNT 0
#define OSK_FONT24_HEIGHT 24

extern const OskGlyph osk_font32_glyphs[95];
extern const OskGlyph osk_font32_icons[10];
extern const uint8_t  osk_font32_bitmap[36930];
extern const OskKern  osk_font32_kern[];
#define OSK_FONT32_KERN_COUNT 0
#define OSK_FONT32_HEIGHT 32

