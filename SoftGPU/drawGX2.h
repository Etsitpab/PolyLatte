/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef SOFTGPU_DRAWGX2_H
#define SOFTGPU_DRAWGX2_H

#include <stdint.h>

typedef struct GX2VertColor { uint8_t r, g, b, a; } GX2VertColor;

#define GX2_MAX_VERTS 24576
#define GX2_MAX_IDX   49152
#define GX2_MK_TAIL   40960
#define GX2_MK_END    (GX2_MAX_VERTS + GX2_MK_TAIL)
_Static_assert(GX2_MK_END <= 65536, "GX2_MK_END must fit u16 indices");
#define GX2_MAX_OPS   2048

#define GX2_EDGE_EPS (1.0f / 256.0f)

typedef struct {
	void     *tex;
	int       iofs, icount;
	uint32_t  page_off;
	int       bpp;
	int       clutP;
	int       blend;
	int       v0;
	int       dx, dy;
	int       tile;
	int       kind;
	int       mflags;
	int       bx, by, bw, bh;
	int       cov;
	int       sx, sy;
	int       cw, ch;
	int       cpy_off;
	uint32_t  tw;
} GX2Op;

#define GX2_TW_PACK(lw3, lh3, x0, y0) \
	(1u | ((uint32_t)(lw3) << 1) | ((uint32_t)(lh3) << 4) | \
	 ((uint32_t)((x0) >> 3) << 7) | ((uint32_t)((y0) >> 3) << 12))
#define GX2_TW_PMX(tw) (((tw) & 1u) ? (1024u | ((((tw) >> 1) & 7u) << 11) | \
	((((tw) >> 7) & 31u) << 14)) : 0u)
#define GX2_TW_PMY(tw) (((tw) & 1u) ? ((((tw) >> 4) & 7u) << 9) | \
	((((tw) >> 12) & 31u) << 12) : 0u)

#define GX2_RAW_TEX ((void *)1)

#define GX2_CPY_SNAP_WORDS (2 * 1024 * 1024)
extern uint16_t    *gx2_cpy_snap;
extern int          gx2_cpy_len;

#define GX2_MSK_ROWS  128
#define GX2_MSK_WORDS (GX2_MSK_ROWS * 1024)

#define GX2_DSTFB_Y0   640
#define GX2_DSTFB_ROWS 512
extern uint16_t    *gx2_msk_bits;
extern int          gx2_msk_len;

extern int          gx2_r_enabled;
#define GX2_OR_TWIN(x) (x)
extern int          gx2_raw;
extern float        *gx2_xy;
extern GX2VertColor *gx2_col;
extern float        *gx2_uv;
extern uint16_t     *gx2_idx;
extern float        *gx2_qd;
extern float        *gx2_qs;
extern GX2Op       *gx2_ops;
#define GX2_COV_MAX 32768
extern uint16_t    *gx2_cov;
extern int          gx2_ncov;
void gx2_vwr_reset(const uint16_t *src);
extern int          gx2_bufsel;
extern int          gx2_buf0;
extern int          gx2_nv, gx2_ni, gx2_nops;
extern int          gx2_ndrop;
extern int          gx2_st_polys, gx2_st_fallback, gx2_st_overflow;
extern int          gx2_st_texpages, gx2_st_texmiss;

void gx2_frame_reset(void);

#endif
