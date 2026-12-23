/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_MENU_FONT_H
#define WIIU_MENU_FONT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct wmf_glyph {
	uint16_t ofs;
	uint8_t  w, h;
	int8_t   xoff;
	int8_t   yoff;
	uint8_t  advance;
} wmf_glyph;

typedef struct wmf_kern {
	uint16_t pair;
	int8_t   delta;
} wmf_kern;

typedef struct wmf_font {
	const wmf_glyph *glyphs;
	const uint8_t   *bitmap;
	const wmf_kern  *kern;
	int              nkern;
	int              height;
} wmf_font;

const wmf_font *wmf_get(int px);

#ifdef __cplusplus
}
#endif
#endif
