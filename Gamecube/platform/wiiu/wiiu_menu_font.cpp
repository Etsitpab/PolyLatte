/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stddef.h>
#include "wui_font_atlas.h"
#include "wiiu_menu_font.h"

static_assert(sizeof(OskGlyph) == sizeof(wmf_glyph) &&
	      offsetof(OskGlyph, advance) == offsetof(wmf_glyph, advance) &&
	      offsetof(OskGlyph, yoff) == offsetof(wmf_glyph, yoff),
	      "OskGlyph / wmf_glyph layout");
static_assert(sizeof(OskKern) == sizeof(wmf_kern) &&
	      offsetof(OskKern, delta) == offsetof(wmf_kern, delta),
	      "OskKern / wmf_kern layout");

static const wmf_font s_fonts[3] = {
	{ (const wmf_glyph *)osk_font16_glyphs, osk_font16_bitmap,
	  (const wmf_kern *)osk_font16_kern, OSK_FONT16_KERN_COUNT, OSK_FONT16_HEIGHT },
	{ (const wmf_glyph *)osk_font24_glyphs, osk_font24_bitmap,
	  (const wmf_kern *)osk_font24_kern, OSK_FONT24_KERN_COUNT, OSK_FONT24_HEIGHT },
	{ (const wmf_glyph *)osk_font32_glyphs, osk_font32_bitmap,
	  (const wmf_kern *)osk_font32_kern, OSK_FONT32_KERN_COUNT, OSK_FONT32_HEIGHT },
};

extern "C" const wmf_font *wmf_get(int px) {
	return px == 16 ? &s_fonts[0] : px == 24 ? &s_fonts[1] :
	       px == 32 ? &s_fonts[2] : NULL;
}
