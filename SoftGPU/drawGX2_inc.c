/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "drawGX2.h"
#include "../Gamecube/platform/wiiu/wiiu_paths.h"
#include "gx2_sync_cov.h"
#include "gx2_mask_scan.h"
#include "gx2_fillrow.h"
#include "gx2_vwr_fill.h"
#include "gx2_dithclr.h"
#include "../Gamecube/platform/wiiu/wiiu_cfg.h"
#include <stdio.h>
#include <SDL2/SDL.h>

int gx2_r_enabled = -1; int gx2_notex_off = 0;
static int gx2_smooth_on(void) { return 0; }
int gx2_trace = 0;
static FILE *gx2_trf;
static void gx2_tr(const char *tag, int a, int b, int c, int dd, int e)
{
	if (!gx2_trf) return;
	fprintf(gx2_trf, "%s %d %d %d %d %d\n", tag, a, b, c, dd, e);
}
void gx2_trace_open(int frame, int pass)
{
	char p[160];
	snprintf(p, sizeof p, WS_SD_ROOT "/shots/ptr_f%02d_%c.txt",
		frame, pass ? 'g' : 's');
	gx2_trf = fopen(p, "w");
}
void gx2_trace_close(void)
{
	if (gx2_trf) { fclose(gx2_trf); gx2_trf = NULL; }
}
void gx2_trace_live_flip(unsigned int fc) { (void)fc; }
#define GX2_VROT_SLOTS 32
#define GX2_VROT_VERTS 128
#define GX2_VSETS 3
static float        gx2_xy_pool[GX2_VSETS][GX2_MK_END * 2 +
				  GX2_VROT_SLOTS * GX2_VROT_VERTS * 2];
static GX2VertColor gx2_col_pool[GX2_VSETS][GX2_MK_END +
				  GX2_VROT_SLOTS * GX2_VROT_VERTS];
static float        gx2_uv_pool[GX2_VSETS][GX2_MK_END * 2 +
				  GX2_VROT_SLOTS * GX2_VROT_VERTS * 2];
static uint16_t     gx2_idx_pool[GX2_VSETS][GX2_MAX_IDX];
int gx2_vsel;
int gx2_vsel3 = -1;
static unsigned     gx2_vrot;
static float        gx2_qd_pool[2][GX2_MAX_VERTS * 32] __attribute__((aligned(32)));
static float        gx2_qs_pool[2][GX2_MAX_VERTS * 8] __attribute__((aligned(32)));
int gx2_bufsel;
int gx2_buf0 = -1;
float        *gx2_xy  = gx2_xy_pool[0];
GX2VertColor *gx2_col = gx2_col_pool[0];
float        *gx2_uv  = gx2_uv_pool[0];
uint16_t     *gx2_idx = gx2_idx_pool[0];
float        *gx2_qd  = gx2_qd_pool[0];
float        *gx2_qs  = gx2_qs_pool[0];
static void gx2_rec_claim(float *rec, int bytes)
{
	extern int wiiu_gx2gpu_dcbz(void);
	if (!wiiu_gx2gpu_dcbz()) return;
	for (int o = 0; o < bytes; o += 32)
		__asm__ volatile("dcbz %0,%1" : : "b"(rec), "r"(o) : "memory");
}
static GX2Op    gx2_ops_pool[2][GX2_MAX_OPS];
GX2Op          *gx2_ops = gx2_ops_pool[0];
static uint16_t gx2_cpy_snap_pool[2][GX2_CPY_SNAP_WORDS];
uint16_t       *gx2_cpy_snap = gx2_cpy_snap_pool[0];
int             gx2_cpy_len;
static uint16_t gx2_msk_pool[2][GX2_MSK_WORDS];
uint16_t       *gx2_msk_bits = gx2_msk_pool[0];
int             gx2_msk_len;
int gx2_nv, gx2_ni, gx2_nops;
static uint16_t gx2_cov_pool[2][GX2_COV_MAX];
uint16_t *gx2_cov = gx2_cov_pool[0];
int gx2_ncov;
static uint16_t gx2_vwr[1024 * 512];
static void gx2_vwr_sync_rect(int x, int y, int w, int h)
{
	extern unsigned short *psxVuw;
	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > 1024) w = 1024 - x;
	if (y + h > 512) h = 512 - y;
	if (w <= 0 || h <= 0)
		return;
	for (int r = 0; r < h; r++)
		memcpy(gx2_vwr + (y + r) * 1024 + x,
		       psxVuw + (y + r) * 1024 + x, (size_t)w * 2);
}
void gx2_vwr_reset(const uint16_t *src)
{
	memcpy(gx2_vwr, src, sizeof(gx2_vwr));
}
int gx2_st_polys, gx2_st_fallback, gx2_st_overflow;
int gx2_tw_emit, gx2_tw_ops, gx2_tw_fb_off, gx2_tw_fb_noraw, gx2_tw_fb_nonpow2,
    gx2_tw_fb_flags, gx2_tw_fb_emit, gx2_tw_fb_cm, gx2_tw_fb_other, gx2_tw_fb_carry;
int gx2_st_texpages, gx2_st_texmiss;
static int gx2_msk_pend = -1;

static int gx2_probe(void)
{
	if (gx2_r_enabled < 0) {
		extern int wiiu_gx2_on(void); gx2_r_enabled = wiiu_gx2_on(); gx2_notex_off = wiiu_cfg_has("gx2_notex");
	}
	return gx2_r_enabled;
}

static int gx2_walks_off(void)
{
	static int v = -1;
	if (v < 0) {
		extern int wiiu_gx2gpu_hires(void);
		v = wiiu_gx2gpu_hires() > 1;
		if (v) SysPrintf("[gx2] SW-exact walks off (hires default)\n");
	}
	return v;
}

static int gx2_quad_sub(void)
{
	static int v = -1;
	if (v < 0) {
		extern int wiiu_gx2gpu_hires(void);
		v = wiiu_gx2gpu_hires() > 1;
	}
	return v;
}
static int gx2_quad_band(void)
{
	static int v = -1;
	if (v < 0) {
		extern int wiiu_gx2gpu_hires(void);
		v = wiiu_gx2gpu_hires() > 1;
	}
	return v;
}
static void gx2_chain_at(const int *ch, int n, const float *px,
			 const float *py, const float *pu, const float *pv,
			 const float *pr, const float *pg, const float *pb,
			 float y, float *o)
{
	int k = 0;
	while (k < n - 2 && (y > py[ch[k + 1]] ||
			     py[ch[k + 1]] <= py[ch[k]]))
		k++;
	int a = ch[k], b = ch[k + 1];
	float dy = py[b] - py[a];
	float t = dy > 1e-6f ? (y - py[a]) / dy : 0.0f;
	if (t < 0.0f) t = 0.0f;
	if (t > 1.0f) t = 1.0f;
	o[0] = px[a] + (px[b] - px[a]) * t;
	o[1] = pu[a] + (pu[b] - pu[a]) * t;
	o[2] = pv[a] + (pv[b] - pv[a]) * t;
	o[3] = pr[a] + (pr[b] - pr[a]) * t;
	o[4] = pg[a] + (pg[b] - pg[a]) * t;
	o[5] = pb[a] + (pb[b] - pb[a]) * t;
}

static int gx2_quad_walk_uv(const float *px, const float *py,
			    const float *pu, const float *pv,
			    float x, float y, float *uo, float *vo)
{
	static const int e[4][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}};
	float xl = 1e30f, xr = -1e30f, ul = 0, vl = 0, ur = 0, vr = 0;
	for (int k = 0; k < 4; k++) {
		int a = e[k][0], b = e[k][1];
		float ya = py[a], yb = py[b];
		if (ya == yb || y < (ya < yb ? ya : yb) || y > (ya > yb ? ya : yb))
			continue;
		float t = (y - ya) / (yb - ya);
		float xe = px[a] + (px[b] - px[a]) * t;
		float ue = pu[a] + (pu[b] - pu[a]) * t;
		float ve = pv[a] + (pv[b] - pv[a]) * t;
		if (xe < xl) { xl = xe; ul = ue; vl = ve; }
		if (xe > xr) { xr = xe; ur = ue; vr = ve; }
	}
	if (xr <= xl) return 0;
	float t = (x - xl) / (xr - xl);
	*uo = ul + (ur - ul) * t;
	*vo = vl + (vr - vl) * t;
	return 1;
}

static int gx2_quad_convex(const short *xs, const short *ys)
{
	static const int o[4] = {0, 1, 3, 2};
	int pos = 0, neg = 0;
	for (int k = 0; k < 4; k++) {
		int a = o[k], b = o[(k + 1) & 3], c = o[(k + 2) & 3];
		long cr = (long)(xs[b] - xs[a]) * (ys[c] - ys[b]) -
			  (long)(ys[b] - ys[a]) * (xs[c] - xs[b]);
		if (cr > 0) pos++; else if (cr < 0) neg++; else return 0;
	}
	return pos == 4 || neg == 4;
}

static int gx2_span(void) { return 0; }

int gx2_bfb_rec = 1;

int gx2_raw = 0;

static int gx2_uploads_this_frame;
#define GX2_OP_CAP 1024
static int gx2_op_limit(void) { return gx2_raw ? GX2_MAX_OPS : GX2_OP_CAP; }

static int gx2_fillrow = -1;
static int gx2_fr_pend;
static unsigned gx2_fr_crow, gx2_fr_full, gx2_fr_frames;
static unsigned long long gx2_fr_saved;
static int gx2_vwrconst = -1;
static unsigned gx2_fr_vwr;
static int gx2_vwrconst_on(void)
{
	if (gx2_vwrconst < 0) {
		extern int wiiu_cfg_has(const char *);
		gx2_vwrconst = 1;
	}
	return gx2_vwrconst;
}
static int gx2_fillrow_on(void)
{
	if (gx2_fillrow < 0) {
		extern int wiiu_cfg_has(const char *);
		gx2_fillrow = 1;
	}
	return gx2_fillrow;
}

int gx2_frame_keeps_set(void)
{
	const int s_ef = 0;
	return !s_ef && gx2_nops == 0 && gx2_ncov == 0 && gx2_cpy_len == 0 &&
	       gx2_msk_len == 0 && gx2_nv == 0 && gx2_ni == 0;
}

void gx2_frame_reset(void)
{
	int keep = gx2_frame_keeps_set();
	{ static unsigned kn, kt; kt++; if (keep) kn++;
	  if ((kt % 1200) == 0) ((void)0); }
	gx2_uploads_this_frame = 0;
	gx2_ndrop = 0;
	gx2_nv = gx2_ni = gx2_nops = gx2_ncov = gx2_cpy_len = 0;
	gx2_msk_len = 0; gx2_msk_pend = -1;
	gx2_fillrow_on();
	if (++gx2_fr_frames % 600 == 0)
		((void)0);
	{ extern int wiiu_gx2gpu_blendfb(void); gx2_bfb_rec = wiiu_gx2gpu_blendfb(); }
	if (keep) return;
	if (gx2_buf0 < 0) {
		gx2_buf0 = 0;
	}
	gx2_bufsel = gx2_buf0 ? 0 : gx2_bufsel ^ 1;
	if (gx2_vsel3 < 0) {
		extern int wiiu_cfg_has(const char *);
		gx2_vsel3 = 1;
	}
	gx2_vsel = gx2_buf0 ? 0 :
		   gx2_vsel3 ? (gx2_vsel + 1) % GX2_VSETS : gx2_bufsel;
	unsigned rot = (gx2_vrot++ % GX2_VROT_SLOTS) * GX2_VROT_VERTS;
	gx2_xy  = gx2_xy_pool[gx2_vsel] + rot * 2;
	gx2_col = gx2_col_pool[gx2_vsel] + rot;
	gx2_uv  = gx2_uv_pool[gx2_vsel] + rot * 2;
	gx2_idx = gx2_idx_pool[gx2_vsel];
	if (gx2_vsel3 > 0) {
		extern void wiiu_gx2_vsel_turn(int v);
		wiiu_gx2_vsel_turn(gx2_vsel);
	}
	gx2_qd  = gx2_qd_pool[gx2_bufsel];
	gx2_qs  = gx2_qs_pool[gx2_bufsel];
	gx2_ops = gx2_ops_pool[gx2_bufsel];
	gx2_cov = gx2_cov_pool[gx2_bufsel];
	gx2_cpy_snap = gx2_cpy_snap_pool[gx2_bufsel];
	gx2_msk_bits = gx2_msk_pool[gx2_bufsel];
}

float *gx2_pool_xy_base(int sel)
{
	return gx2_xy_pool[(unsigned)sel % GX2_VSETS];
}
int gx2_pool_nsets(void) { return GX2_VSETS; }
unsigned gx2_pool_xy_floats(void)
{
	return (GX2_MK_END + GX2_VROT_SLOTS * GX2_VROT_VERTS) * 2;
}

static uint32_t gx2_op_pageoff;
static uint32_t gx2_op_tw;
static int gx2_op_bpp, gx2_op_clutP, gx2_op_blend;
static int gx2_op_dx, gx2_op_dy, gx2_op_tile;
static int gx2_cmk_off;
static int gx2_op_qwalk;
static int gx2_op_span;
static int gx2_op_band;
static int   gx2_mf_msk;
static int   gx2_op_dith;
static int   gx2_op_sfloor;
static int   gx2_op_shw;
static int   gx2_op_spair;
static int   gx2_op_rect;
static float gx2_msk_p[8];

static GX2Op *gx2_op_for(void *tex, int icount)
{
	GX2Op *op;
	int mf = ((bCheckMask && !gx2_cmk_off) ? 1 : 0) |
	         (gx2_op_qwalk ? 2 : 0) | (gx2_mf_msk ? 4 : 0) |
	         (sSetMask ? 8 : 0) | (gx2_op_span ? 16 : 0) |
	         (gx2_op_dith ? 32 : 0) | (gx2_op_sfloor ? 64 : 0) |
	         (gx2_op_shw ? 128 : 0) | (gx2_op_spair ? 256 : 0) |
	         (gx2_op_band ? 512 : 0) | (gx2_op_rect ? 1024 : 0);
	const uint32_t twv = gx2_op_tw;
	gx2_op_tw = 0;
	if (twv) gx2_tw_emit++;
	gx2_tr("op", (int)gx2_op_pageoff, gx2_op_bpp | (gx2_op_blend << 4),
	       gx2_op_clutP, mf, icount);
	gx2_tr("dxy", gx2_op_dx, gx2_op_dy, drawW - gx2_op_dx + 1,
	       drawH - gx2_op_dy + 1, tex ? 1 : 0);
	gx2_cmk_off = 0;
	gx2_op_qwalk = 0;
	gx2_op_span = 0;
	gx2_mf_msk = 0;
	gx2_op_band = 0;
	gx2_op_dith = 0;
	gx2_op_sfloor = 0;
	gx2_op_shw = 0;
	gx2_op_spair = 0;
	gx2_op_rect = 0;
	if (gx2_nops > 0 && gx2_ops[gx2_nops-1].kind == 0 && !(mf & 1024) &&
	    gx2_ops[gx2_nops-1].tex == tex &&
	    gx2_ops[gx2_nops-1].blend == gx2_op_blend &&
	    (gx2_op_blend == 0 || !gx2_bfb_rec) &&
	    gx2_ops[gx2_nops-1].page_off == gx2_op_pageoff &&
	    gx2_ops[gx2_nops-1].tw == twv &&
	    gx2_ops[gx2_nops-1].bpp == gx2_op_bpp &&
	    gx2_ops[gx2_nops-1].clutP == gx2_op_clutP &&
	    gx2_ops[gx2_nops-1].dx == gx2_op_dx &&
	    gx2_ops[gx2_nops-1].dy == gx2_op_dy &&
	    gx2_ops[gx2_nops-1].cw == drawW - gx2_op_dx + 1 &&
	    gx2_ops[gx2_nops-1].ch == drawH - gx2_op_dy + 1 &&
	    gx2_ops[gx2_nops-1].mflags == mf &&
	    gx2_ops[gx2_nops-1].iofs + gx2_ops[gx2_nops-1].icount == gx2_ni) {
		op = &gx2_ops[gx2_nops-1];
		op->icount += icount;
		return op;
	}
	if (gx2_nops >= gx2_op_limit() || gx2_nops >= GX2_MAX_OPS) {
		gx2_st_overflow++; gx2_ndrop++; return NULL;
	}
	op = &gx2_ops[gx2_nops++];
	op->tex = tex; op->iofs = gx2_ni; op->icount = icount;
	op->page_off = gx2_op_pageoff; op->bpp = gx2_op_bpp;
	op->tw = twv;
	if (twv) gx2_tw_ops++;
	op->clutP = gx2_op_clutP; op->blend = gx2_op_blend;
	op->v0 = gx2_nv; op->dx = gx2_op_dx; op->dy = gx2_op_dy;
	op->tile = gx2_op_tile;
	op->kind = 0;
	op->mflags = mf;
	op->cw = drawW - gx2_op_dx + 1;
	op->ch = drawH - gx2_op_dy + 1;
	return op;
}

static int gx2_room(int nv, int ni)
{
	if (gx2_nv + nv > GX2_MAX_VERTS || gx2_ni + ni > GX2_MAX_IDX) {
		gx2_st_overflow++;
		return 0;
	}
	return 1;
}

static int gx2_msk_snap_bbox(int x0, int y0, int x1, int y1)
{
	extern unsigned short *psxVuw;
	if (x0 < drawX) x0 = drawX;
	if (y0 < drawY) y0 = drawY;
	if (x1 > drawW + 1) x1 = drawW + 1;
	if (y1 > drawH + 1) y1 = drawH + 1;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > 1024) x1 = 1024;
	if (y1 > 512) y1 = 512;
	int w = x1 - x0, h = y1 - y0;
	if (w <= 0 || h <= 0) return -1;
	int base = (gx2_msk_len + 15) & ~15;
	if (base + w * h > GX2_MSK_WORDS * 16) return -1;
	memset(gx2_msk_bits + (base >> 4), 0,
	       ((w * h + 15) >> 4) * sizeof(uint16_t));
	uint16_t *wb = gx2_msk_bits + (base >> 4);
	int off = 0;
	for (int y = y0; y < y1; y++) {
		const unsigned short *r = psxVuw + y * 1024 + x0;
		for (int x = 0; x < w; x++, off++)
			if (GETLE16(&r[x]) & 0x8000)
				wb[off >> 4] |= (uint16_t)(1u << (off & 15));
	}
	gx2_msk_len = base + w * h;
	gx2_msk_p[0] = (float)x0; gx2_msk_p[1] = (float)y0;
	gx2_msk_p[2] = (float)w;  gx2_msk_p[3] = (float)base;
	gx2_msk_p[4] = (float)h;
	gx2_msk_p[5] = gx2_msk_p[6] = gx2_msk_p[7] = 0.0f;
	return base;
}
static int gx2_msk_snap_poly(const short *xs, const short *ys, int nv)
{
	int x0 = 1024, y0 = 512, x1 = -1, y1 = -1;
	for (int i = 0; i < nv; i++) {
		if (xs[i] < x0) x0 = xs[i];
		if (xs[i] + 1 > x1) x1 = xs[i] + 1;
		if (ys[i] < y0) y0 = ys[i];
		if (ys[i] + 1 > y1) y1 = ys[i] + 1;
	}
	return gx2_msk_snap_bbox(x0, y0, x1, y1);
}
static int gx2_msk_snap_lx(int nv)
{
	const short xs[4] = {lx0,lx1,lx2,lx3};
	const short ys[4] = {ly0,ly1,ly2,ly3};
	return gx2_msk_snap_poly(xs, ys, nv);
}
static void gx2_msk_qd_put(int v, int nv)
{
	for (int i = 0; i < nv; i++)
		memcpy(gx2_qd + (v + i) * 32, gx2_msk_p, sizeof gx2_msk_p);
}

int gx2_dbg_offx, gx2_dbg_offy;
unsigned long long gx2_cyc_lookup, gx2_cyc_expand, gx2_cyc_inval,
                   gx2_cyc_dispatch;

static int gx2_blend_alpha(void)
{
	switch (gx2_op_blend) {
	case 1: return 128;
	case 4: return 64;
	default: return 255;
	}
}

static void gx2_col_put(int v, int r, int g, int b)
{
	GX2VertColor *c = &gx2_col[v];
	c->r = r; c->g = g; c->b = b; c->a = gx2_blend_alpha();
}

#include "gx2_emit_idx.h"
#include "gx2_quad_edges.h"
#include "gx2_span_grow.h"

static void gx2_emit_idx(int v, int nv, int swsplit)
{
	gx2_emit_idx_ix(&gx2_idx[gx2_ni], gx2_xy, v, nv, swsplit);
}

#define GX2_TEX_SLOTS 192
#define GX2_ATLAS_COLS 16
#define GX2_ATLAS_ROWS 12
#define GX2_ATLAS_W (GX2_ATLAS_COLS * 256)
#define GX2_ATLAS_H (GX2_ATLAS_ROWS * 256)
static SDL_Texture *gx2_atlas;
static int gx2_last_tile = -1;
typedef struct {
	uint32_t page_off;
	int      bpp, clutP;
	int      used;
	int      ex0, ey0, ex1, ey1;
	int      px0, py0, px1, py1;
	int      dirty;
	SDL_Texture *tex;
	int x0, y0, x1, y1;
	uint32_t lru;
} GX2TexSlot;

static GX2TexSlot gx2_tex[GX2_TEX_SLOTS];
static uint32_t gx2_tex_lru;
static int gx2_cov_x0 = 1024, gx2_cov_y0 = 512,
           gx2_cov_x1 = 0, gx2_cov_y1 = 0;
#define GX2_UPLOAD_CAP 48
static uint32_t gx2_rgba_page[256 * 256];
static int16_t  gx2_tex_hash[256];

static int gx2_tex_hash_idx(uint32_t page_off, int bpp, int clutP)
{
	uint32_t h = (page_off >> 9) ^ (clutP * 2654435761u) ^ (bpp << 4);
	return (h >> 16 ^ h) & 255;
}

static uint32_t gx2_psx_rgb(uint16_t c)
{
	uint32_t a = c ? 0xff000000u : 0;
	return a | ((c & 0x1f) << 19) |
		(((c >> 5) & 0x1f) << 11) | (((c >> 10) & 0x1f) << 3);
}

static void gx2_expand_page(GX2TexSlot *s, int bpp, int clX, int clY,
			    int x0, int y0, int x1, int y1)
{
	const uint8_t *vub = (const uint8_t *)psxVub;
	const uint16_t *vw = (const uint16_t *)psxVub;
	uint32_t YAdj = s->page_off;
	const int pgX = (int)((s->page_off & 2047) >> 1);
	const int pgY = (int)(s->page_off >> 11);
	int clutP = (clY << 10) + clX;

	for (int v = y0; v < y1; v++) {
		uint32_t *row = &gx2_rgba_page[v * 256];
		uint32_t line = (v << 11) & 0x7f800;
		if (bpp == 2) {
			const uint16_t *src =
				&vw[((pgY + v) << 10) + pgX];
			for (int u = x0; u < x1; u++)
				row[u] = gx2_psx_rgb(GETLE16(&src[u]));
		} else {
			const uint8_t *src = &vub[line + YAdj];
			if (bpp == 0)
				for (int u = x0; u < x1; u++)
					row[u] = gx2_psx_rgb(GETLE16(&vw[clutP +
						((src[u >> 1] >> ((u & 1) << 2)) & 0xf)]));
			else
				for (int u = x0; u < x1; u++)
					row[u] = gx2_psx_rgb(GETLE16(&vw[clutP + src[u]]));
		}
	}
}

static void *gx2_tex_lookup(int clX, int clY, int nx0, int ny0, int nx1, int ny1)
{
	extern unsigned long long wiiu_osticks_now(void);
	extern SDL_Renderer *wiiu_sdl_rend;
	unsigned long long _c0 = wiiu_osticks_now();
	if (!wiiu_sdl_rend) return NULL;
	if (!gx2_atlas) {
		gx2_atlas = SDL_CreateTexture(wiiu_sdl_rend,
			SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
			GX2_ATLAS_W, GX2_ATLAS_H);
		if (!gx2_atlas) return NULL;
		SDL_SetTextureBlendMode(gx2_atlas, SDL_BLENDMODE_BLEND);
	}
	int bpp = GlobalTextTP;
	uint32_t page_off = (GlobalTextAddrY << 11) + (GlobalTextAddrX << 1);
	int clutP = bpp == 2 ? 0 : ((clY << 10) + clX);
	int oldest = -1; uint32_t old_lru = ~0u;
	int hh = gx2_tex_hash_idx(page_off, bpp, clutP);
	GX2TexSlot *hit = NULL;
	if (gx2_tex_hash[hh] >= 0) {
		GX2TexSlot *s = &gx2_tex[gx2_tex_hash[hh]];
		if (s->tex && s->used && s->page_off == page_off &&
		    s->bpp == bpp && s->clutP == clutP)
			hit = s;
	}
	if (!hit)
	for (int i = 0; i < GX2_TEX_SLOTS; i++) {
		GX2TexSlot *s = &gx2_tex[i];
		if (s->tex && s->used && s->page_off == page_off &&
		    s->bpp == bpp && s->clutP == clutP) {
			hit = s; gx2_tex_hash[hh] = i;
			break;
		}
		if (s->lru < old_lru) { old_lru = s->lru; oldest = i; }
	}
	if (hit) {
		GX2TexSlot *s = hit;
		if (nx0 < s->ex0 || ny0 < s->ey0 || nx1 > s->ex1 ||
		    ny1 > s->ey1) {
			if (!s->dirty) {
				if (gx2_uploads_this_frame >= GX2_UPLOAD_CAP) {
					gx2_st_texmiss++;
					gx2_cyc_lookup += wiiu_osticks_now() - _c0;
					return NULL;
				}
				s->dirty = 1; gx2_uploads_this_frame++;
				s->px0 = s->ex0; s->py0 = s->ey0;
				s->px1 = s->ex1; s->py1 = s->ey1;
			}
			if (nx0 < s->px0) s->px0 = nx0;
			if (ny0 < s->py0) s->py0 = ny0;
			if (nx1 > s->px1) s->px1 = nx1;
			if (ny1 > s->py1) s->py1 = ny1;
		}
		s->lru = ++gx2_tex_lru;
		gx2_last_tile = (int)(s - gx2_tex);
		gx2_cyc_lookup += wiiu_osticks_now() - _c0;
		return s->tex;
	}
	if (gx2_uploads_this_frame >= GX2_UPLOAD_CAP) {
		gx2_st_texmiss++;
		gx2_cyc_lookup += wiiu_osticks_now() - _c0;
		return NULL;
	}
	gx2_uploads_this_frame++;
	GX2TexSlot *s = &gx2_tex[oldest];
	s->tex = gx2_atlas;
	s->ex0 = s->ey0 = 0; s->ex1 = s->ey1 = -1;
	s->px0 = nx0; s->py0 = ny0; s->px1 = nx1; s->py1 = ny1;
	s->dirty = 1;
	s->page_off = page_off; s->bpp = bpp; s->clutP = clutP;
	s->used = 1;
	gx2_tex_hash[hh] = oldest;
	s->lru = ++gx2_tex_lru;
	s->x0 = GlobalTextAddrX;
	s->x1 = GlobalTextAddrX + (bpp == 0 ? 64 : bpp == 1 ? 128 : 256);
	s->y0 = GlobalTextAddrY;
	s->y1 = GlobalTextAddrY + 256;
	if (bpp != 2) {
		if (clY < s->y0) s->y0 = clY;
		if (clY + 1 > s->y1) s->y1 = clY + 1;
		if (clX < s->x0) s->x0 = clX;
		int cxe = clX + (bpp == 0 ? 16 : 256);
		if (cxe > s->x1) s->x1 = cxe;
	}
	if (s->x0 < gx2_cov_x0) gx2_cov_x0 = s->x0;
	if (s->y0 < gx2_cov_y0) gx2_cov_y0 = s->y0;
	if (s->x1 > gx2_cov_x1) gx2_cov_x1 = s->x1;
	if (s->y1 > gx2_cov_y1) gx2_cov_y1 = s->y1;
	gx2_st_texpages++;
	gx2_last_tile = oldest;
	gx2_cyc_lookup += wiiu_osticks_now() - _c0;
	return s->tex;
}

void gx2_tex_invalidate(int x, int y, int w, int h);
static void gx2_slots_invalidate(int x, int y, int w, int h);

static void gx2_clip_drawarea(int *x, int *y, int *w, int *h)
{
	if (*x < drawX) { *w -= drawX - *x; *x = drawX; }
	if (*y < drawY) { *h -= drawY - *y; *y = drawY; }
	if (*x + *w > drawW + 1) *w = drawW + 1 - *x;
	if (*y + *h > drawH + 1) *h = drawH + 1 - *y;
}

static int gx2_cov_record(int x, int y, int w, int h)
{
	extern unsigned short *psxVuw;
	return gx2_cov_record_rows((const uint16_t *)psxVuw, gx2_vwr,
				   gx2_cov, &gx2_ncov, GX2_COV_MAX,
				   1024, 512, x, y, w, h);
}

int gx2_ndrop = 0;

static int gx2_mark_snap(GX2Op *op, int x, int y, int w, int h, int prior,
			 int crow)
{
	extern unsigned short *psxVuw;
	int cx = x, cy = y, cw = w, ch = h;
	if (!gx2_fr_clip(&cx, &cy, &cw, &ch)) return 0;
	if (op->cpy_off < 0) {
		if (prior > 0) return 0;
		op->cpy_off = gx2_cpy_len;
	} else if (op->cpy_off + prior != gx2_cpy_len) {
		op->cpy_off = -1;
		return 0;
	}
	crow = crow && prior == 0;
	const int nw = gx2_fr_words(cw, ch, crow);
	if (gx2_cpy_len + nw > GX2_CPY_SNAP_WORDS) {
		op->cpy_off = -1;
		return 0;
	}
	if (crow) {
		memcpy(gx2_cpy_snap + gx2_cpy_len, psxVuw + cy * 1024 + cx, cw * 2);
		op->mflags |= GX2_MK_FILLROW;
		gx2_fr_crow++;
		gx2_fr_saved += (unsigned long long)cw * (ch - 1);
	} else
		for (int r = 0; r < ch; r++)
			memcpy(gx2_cpy_snap + gx2_cpy_len + r * cw,
			       psxVuw + (cy + r) * 1024 + cx, cw * 2);
	gx2_cpy_len += nw;
	return crow;
}

static void gx2_mark_dirty(int x, int y, int w, int h, int all, int cov,
			   int crow)
{
	if (w <= 0 || h <= 0) return;
	if (all && cov < 0 && gx2_nops > 0 &&
	    x >= 0 && y >= 0 && x + w <= 1024 && y + h <= 512) {
		GX2Op *p = &gx2_ops[gx2_nops - 1];
		if (p->kind == 1 && p->mflags == 1 &&
		    p->bx >= 0 && p->by >= 0 && p->bh == 1 &&
		    y == p->by && h == 1 && x == p->bx + p->bw) {
			int prior = p->bw * p->bh;
			p->bw += w;
			gx2_tr("mark", x, y, w, h, all);
			gx2_mark_snap(p, x, y, w, h, prior, 0);
			if (crow) gx2_fr_full++;
			return;
		}
		if (p->kind == 1 && p->mflags == 1 &&
		    p->bx >= 0 && p->by >= 0 &&
		    x == p->bx && w == p->bw && y == p->by + p->bh) {
			int prior = p->bw * p->bh;
			p->bh += h;
			gx2_tr("mark", x, y, w, h, all);
			gx2_mark_snap(p, x, y, w, h, prior, 0);
			if (crow) gx2_fr_full++;
			return;
		}
	}
	if (gx2_nops >= gx2_op_limit() ||
	    gx2_nops >= GX2_MAX_OPS) {
		gx2_ndrop++;
		return;
	}
	GX2Op *op = &gx2_ops[gx2_nops++];
	gx2_tr("mark", x, y, w, h, all);
	op->kind = 1; op->tex = NULL;
	op->mflags = all;
	op->cov = cov;
	op->bx = x; op->by = y; op->bw = w; op->bh = h;
	op->blend = 0;
	op->v0 = gx2_nv; op->iofs = gx2_ni; op->icount = 0;
	op->dx = gx2_op_dx; op->dy = gx2_op_dy;
	op->page_off = op->bpp = op->clutP = 0; op->tile = -1;
	op->tw = 0;
	op->cw = op->ch = 0;
	op->cpy_off = -1;
	if (!gx2_mark_snap(op, x, y, w, h, 0, crow) && crow) gx2_fr_full++;
}

static int gx2_poly_clip_bbox(int nv, int *x, int *y, int *w, int *h)
{
	int x0 = 1024, y0 = 1024, x1 = -1, y1 = -1;
	const short xs[4] = {lx0,lx1,lx2,lx3};
	const short ys[4] = {ly0,ly1,ly2,ly3};
	for (int i = 0; i < nv; i++) {
		if (xs[i] < x0) x0 = xs[i];
		if (ys[i] < y0) y0 = ys[i];
		if (xs[i] > x1) x1 = xs[i];
		if (ys[i] > y1) y1 = ys[i];
	}
	if (x0 > 0) x0--;
	int cw = x1 - x0 + 1, ch = y1 - y0 + 1;
	gx2_clip_drawarea(&x0, &y0, &cw, &ch);
	if (cw <= 0 || ch <= 0) return 0;
	*x = x0; *y = y0; *w = cw; *h = ch;
	return 1;
}
static int gx2_fill_masked(int x0, int y0, int x1, int y1);
static int gx2_msk_clear_gap(int nv)
{
	if (sSetMask) return 0;
	int x, y, w, h;
	if (!gx2_poly_clip_bbox(nv, &x, &y, &w, &h)) return 0;
	return gx2_fill_masked(x, y, x + w, y + h);
}
static void gx2_mark_poly_bbox(int nv)
{
	int x, y, w, h;
	if (gx2_poly_clip_bbox(nv, &x, &y, &w, &h))
		gx2_tex_invalidate(x, y, w, h);
}
static void gx2_slots_poly_bbox(int nv)
{
	int x, y, w, h;
	if (gx2_poly_clip_bbox(nv, &x, &y, &w, &h))
		gx2_slots_invalidate(x, y, w, h);
}

void gx2_flush_uploads(void)
{
	extern unsigned long long wiiu_osticks_now(void);
	if (!gx2_atlas) return;
	for (int i = 0; i < GX2_TEX_SLOTS; i++) {
		GX2TexSlot *s = &gx2_tex[i];
		if (!s->dirty) continue;
		s->dirty = 0;
		if (!s->used || !s->tex) continue;
		int x0 = s->px0, y0 = s->py0, x1 = s->px1, y1 = s->py1;
		if (x1 <= x0 || y1 <= y0) continue;
		unsigned long long _e0 = wiiu_osticks_now();
		gx2_expand_page(s, s->bpp,
			s->clutP & 0x3f0, (s->clutP >> 10) & 511,
			x0, y0, x1, y1);
		SDL_Rect r = { (i % GX2_ATLAS_COLS) * 256 + x0,
			       (i / GX2_ATLAS_COLS) * 256 + y0,
			       x1 - x0, y1 - y0 };
		if (!SDL_UpdateTexture(gx2_atlas, &r,
				gx2_rgba_page + y0 * 256 + x0, 256 * 4)) {
			s->ex0 = x0; s->ey0 = y0; s->ex1 = x1; s->ey1 = y1;
			gx2_st_texpages++;
		}
		gx2_cyc_expand += wiiu_osticks_now() - _e0;
	}
}

static void gx2_slots_invalidate(int x, int y, int w, int h)
{
	if (x < gx2_cov_x1 && x + w > gx2_cov_x0 &&
	    y < gx2_cov_y1 && y + h > gx2_cov_y0)
	for (int i = 0; i < GX2_TEX_SLOTS; i++) {
		GX2TexSlot *s = &gx2_tex[i];
		if (s->tex && s->used &&
		    x < s->x1 && x + w > s->x0 && y < s->y1 && y + h > s->y0) {
			s->used = 0;
			s->ex1 = s->ey1 = -1;
			s->dirty = 0;
		}
	}
}

static void gx2_tex_invalidate_impl(int x, int y, int w, int h, int all)
{
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	gx2_slots_invalidate(x, y, w, h);
	gx2_cyc_inval += wiiu_osticks_now() - _c0;
	if (gx2_r_enabled > 0) {
		int cov = all ? -1 : gx2_cov_record(x, y, w, h);
		if (all && gx2_fr_pend && gx2_vwrconst_on()) {
			extern unsigned short *psxVuw;
			extern int wiiu_gx2gpu_dcbz(void);
			int cx = x, cy = y, cw = w, ch = h;
			if (gx2_fr_clip(&cx, &cy, &cw, &ch)) {
				gx2_vwr_fill_rect(gx2_vwr, cx, cy, cw, ch,
					psxVuw[cy * 1024 + cx],
					wiiu_gx2gpu_dcbz());
				gx2_fr_vwr++;
			}
		} else if (all) {
			extern unsigned short *psxVuw;
			for (int r = 0; r < h; r++) {
				int yy = y + r, cx = x < 0 ? 0 : x,
				    cw = w - (cx - x);
				if (yy < 0 || yy >= 512) continue;
				if (cx + cw > 1024) cw = 1024 - cx;
				if (cw <= 0) continue;
				memcpy(gx2_vwr + yy * 1024 + cx,
				       psxVuw + yy * 1024 + cx, cw * 2);
			}
		}
		gx2_mark_dirty(x, y, w, h, all, cov, all && gx2_fr_pend);
	}
}
void gx2_tex_invalidate(int x, int y, int w, int h)
{
	gx2_clip_drawarea(&x, &y, &w, &h);
	if (w <= 0 || h <= 0) return;
	gx2_tex_invalidate_impl(x, y, w, h, 0);
}
void gx2_tex_invalidate_full(int x, int y, int w, int h)
{
	gx2_tex_invalidate_impl(x, y, w, h, 1);
}

void gx2_vram_copy(int sx, int sy, int dx, int dy, int w, int h)
{
	gx2_slots_invalidate(dx, dy, w, h);
	if (gx2_r_enabled <= 0 || w <= 0 || h <= 0)
		return;
	if (gx2_nops >= gx2_op_limit() || gx2_nops >= GX2_MAX_OPS) {
		gx2_ndrop++;
		return;
	}
	GX2Op *op = &gx2_ops[gx2_nops++];
	memset(op, 0, sizeof(*op));
	op->kind = 2; op->tile = -1;
	op->sx = sx; op->sy = sy;
	op->bx = dx; op->by = dy; op->bw = w; op->bh = h;
	op->v0 = gx2_nv; op->iofs = gx2_ni;
	op->dx = gx2_op_dx; op->dy = gx2_op_dy;
	op->cpy_off = -1;
	{
		extern unsigned short *psxVuw;
		int csx = sx, csy = sy, cdx = dx, cdy = dy,
		    cw = w, ch = h, r;
		if (cdx < 0) { csx -= cdx; cw += cdx; cdx = 0; }
		if (cdy < 0) { csy -= cdy; ch += cdy; cdy = 0; }
		if (cdx + cw > 1024) cw = 1024 - cdx;
		if (cdy + ch > 512) ch = 512 - cdy;
		if (csx < 0) { cdx -= csx; cw += csx; csx = 0; }
		if (csy < 0) { cdy -= csy; ch += csy; csy = 0; }
		if (csx + cw > 1024) cw = 1024 - csx;
		if (csy + ch > 512) ch = 512 - csy;
		if (cw > 0 && ch > 0 &&
		    gx2_cpy_len + cw * ch <= GX2_CPY_SNAP_WORDS) {
			op->cpy_off = gx2_cpy_len;
			for (r = 0; r < ch; r++)
				memcpy(gx2_cpy_snap + gx2_cpy_len + r * cw,
				       psxVuw + ((cdy + r) & 0x1ff) * 1024 +
				       (cdx & 0x3ff), cw * 2);
			gx2_cpy_len += cw * ch;
		}
	}
}

static void gx2_soft_DrawSoftwareSprite(unsigned char *baseAddr,
                                      short w, short h,
                                      int32_t tx, int32_t ty);
static void gx2_soft_DrawSoftwareLineFlat(int32_t rgb);
static void gx2_soft_DrawSoftwareLineShade(int32_t rgb0, int32_t rgb1);
static void gx2_soft_FillSoftwareArea(short x0, short y0, short x1,
                                      short y1, unsigned short col);
void gx2_soft_FillSoftwareAreaTrans(short x0, short y0, short x1,
                                    short y1, unsigned short col);
static void gx2_soft_fallback_flat(int nv, int32_t rgb);
static void gx2_soft_fallback_gouraud(int nv, int32_t r1, int32_t r2,
                                      int32_t r3, int32_t r4);
static int gx2_fill_masked(int x0, int y0, int x1, int y1);
static int gx2_take_flags(int allow_mirror, int cm_ok)
{
	if (!gx2_probe()) return 0;
	if (bUsingTWin) {
		if (cm_ok) gx2_tw_fb_cm++; else gx2_tw_fb_other++;
		gx2_st_fallback++; return 0;
	}
	if (bCheckMask && !cm_ok) { gx2_st_fallback++; return 0; }
	if (usMirror && !allow_mirror) { gx2_st_fallback++; return 0; }
	gx2_op_blend = DrawSemiTrans ? (GlobalTextABR + 1) : 0;
	gx2_op_dx = drawX; gx2_op_dy = drawY;
	gx2_op_tile = -1;
	gx2_op_pageoff = 0; gx2_op_bpp = 0; gx2_op_clutP = 0;
	gx2_op_tw = 0;
	gx2_dbg_offx = PSXDisplay.DrawOffset.x;
	gx2_dbg_offy = PSXDisplay.DrawOffset.y;
	return 1;
}
static const int gx2_tw_off = 0;
static int gx2_take(void)
{
	if (!bUsingTWin) return gx2_take_flags(0, 0);
	const int w = TWin.Position.x1, h = TWin.Position.y1;
	const int x0 = TWin.Position.x0, y0 = TWin.Position.y0;
	if (gx2_tw_off) { gx2_tw_fb_off++; return gx2_take_flags(0, 0); }
	if (!gx2_raw)   { gx2_tw_fb_noraw++; return gx2_take_flags(0, 0); }
	if (w < 8 || w > 256 || (w & (w - 1)) || h < 8 || h > 256 || (h & (h - 1)) ||
	    (x0 & 7) || (y0 & 7) || x0 < 0 || y0 < 0 || x0 > 248 || y0 > 248 ||
	    TWin.xmask != w - 1 || TWin.ymask != h - 1) {
		gx2_tw_fb_nonpow2++; return gx2_take_flags(0, 0);
	}
	if (GlobalTextTP == 1 && GlobalTextAddrX * 2 + x0 >= 2048) { gx2_tw_fb_carry++; return gx2_take_flags(0, 0); }
	const int lw3 = __builtin_ctz((unsigned)w) - 3, lh3 = __builtin_ctz((unsigned)h) - 3;
	const BOOL t = bUsingTWin;
	bUsingTWin = FALSE;
	const int r = gx2_take_flags(0, 0);
	bUsingTWin = t;
	if (!r) { gx2_tw_fb_flags++; return 0; }
	gx2_op_tw = GX2_TW_PACK(lw3, lh3, x0, y0);
	return 1;
}
static int gx2_take_untex_f(int cm_ok)
{
	const BOOL tw = bUsingTWin;
	bUsingTWin = FALSE;
	const int r = gx2_take_flags(1, cm_ok);
	bUsingTWin = tw;
	return r;
}
static int gx2_take_untex(void) { return gx2_take_untex_f(0); }

static int gx2_poly_flat_emit(int nv, int32_t rgb)
{
	const short xs[4] = {lx0,lx1,lx2,lx3};
	const short ys[4] = {ly0,ly1,ly2,ly3};
	int ni = nv == 3 ? 3 : 6;
	static const int zuv[4] = {0,0,0,0};
	float spq[32];
	int sp = gx2_span() >= 2 &&
		 (nv == 4 ? gx2_quad_edges(xs, ys, zuv, zuv, spq)
		  : nv == 3 ? gx2_tri_edges(xs, ys, zuv, zuv, spq) : 0);
	int msk_pend = gx2_msk_pend; gx2_msk_pend = -1;
	int msk = (bCheckMask && !gx2_cmk_off)
		? (msk_pend >= 0 ? msk_pend : gx2_msk_snap_poly(xs, ys, nv))
		: -1;
	if (msk >= 0) sp = 0;
	if (!gx2_room(nv + (sp ? ni : 0), ni))
		return 0;
	gx2_mf_msk = msk >= 0;
	gx2_op_qwalk = sp;
	gx2_op_span = sp;
	if (!gx2_op_for(NULL, ni))
		return 0;
	int v = gx2_nv;
	for (int i = 0; i < nv; i++) {
		gx2_xy[(v+i)*2+0] = (float)xs[i];
		gx2_xy[(v+i)*2+1] = (float)ys[i];
		gx2_uv[(v+i)*2+0] = gx2_uv[(v+i)*2+1] = 0.0f;
		gx2_col_put(v+i, rgb & 0xff, (rgb >> 8) & 0xff,
			(rgb >> 16) & 0xff);
	}
	if (sp)
		for (int i = 0; i < nv; i++)
			gx2_rec_claim(gx2_qd + (v+i)*32, 128),
			memcpy(gx2_qd + (v+i)*32, spq, 32*sizeof(float));
	if (msk >= 0)
		gx2_msk_qd_put(v, nv);
	gx2_emit_idx(v, nv, 0);
	if (sp) {
		int gn = (nv == 4)
			? gx2_span_grow_quad(&gx2_idx[gx2_ni], gx2_xy, gx2_uv,
					     (unsigned char *)gx2_col, gx2_qd,
					     v + nv, spq, GX2_SPAN_DELTA)
			: -1;
		nv += gn >= 0 ? gn :
			gx2_span_grow(&gx2_idx[gx2_ni], ni/3, gx2_xy, gx2_uv,
				      (unsigned char *)gx2_col, gx2_qd,
				      v + nv, spq);
	}
	gx2_nv += nv; gx2_ni += ni;
	gx2_st_polys++;
	return 1;
}
static int gx2_poly_flat(int nv, int32_t rgb)
{
	if (!gx2_poly_flat_emit(nv, rgb)) {
		gx2_soft_fallback_flat(nv, rgb); return 0;
	}
	if (GX2_OR_TWIN(sSetMask || gx2_msk_clear_gap(nv))) {
		if (nv == 3) gx2_soft_drawPoly3F(rgb);
		else gx2_soft_drawPoly4F(rgb);
		gx2_slots_poly_bbox(nv);
	}
	return 1;
}

static int gx2_poly_gouraud_emit(int nv, int32_t rgb1, int32_t rgb2,
                                 int32_t rgb3, int32_t rgb4)
{
	const short xs[4] = {lx0,lx1,lx2,lx3};
	const short ys[4] = {ly0,ly1,ly2,ly3};
	const int32_t rgbs[4] = {rgb1,rgb2,rgb3,rgb4};
	int ni = nv == 3 ? 3 : 6;
	static const int zuv[4] = {0,0,0,0};
	float spq[32], spq2[32];
	int sp = gx2_span() >= 2 &&
		 (nv == 3 ? gx2_tri_edges(xs, ys, zuv, zuv, spq)
		  : nv == 4 ? 1 : 0);
	int msk_pend = gx2_msk_pend; gx2_msk_pend = -1;
	int msk = (bCheckMask && !gx2_cmk_off)
		? (msk_pend >= 0 ? msk_pend : gx2_msk_snap_poly(xs, ys, nv))
		: -1;
	if (msk >= 0) sp = 0;
	int shw = 0;
	if (!sp && msk < 0 && !gx2_walks_off()) {
		if (nv == 3)
			shw = gx2_tri_edges(xs, ys, zuv, zuv, spq) ? 1 : 0;
		else if (nv == 4) {
			const short t0x[3] = {xs[0], xs[1], xs[2]};
			const short t0y[3] = {ys[0], ys[1], ys[2]};
			const short t1x[3] = {xs[1], xs[3], xs[2]};
			const short t1y[3] = {ys[1], ys[3], ys[2]};
			shw = (gx2_tri_edges(t0x, t0y, zuv, zuv, spq) &&
			       gx2_tri_edges(t1x, t1y, zuv, zuv, spq2))
			      ? 2 : 0;
		}
	}
	int vn = shw == 2 ? 6 : nv;
	if (!gx2_room(vn + (sp ? ni : 0), ni))
		return 0;
	gx2_mf_msk = msk >= 0;
	gx2_op_qwalk = sp | shw;
	gx2_op_span = sp;
	gx2_op_dith = (iDither != 0);
	gx2_op_sfloor = !gx2_smooth_on();
	if (!gx2_op_for(NULL, ni))
		return 0;
	int v = gx2_nv;
	static const int vmap[6] = {0, 1, 2, 1, 3, 2};
	for (int i = 0; i < vn; i++) {
		int s = shw == 2 ? vmap[i] : i;
		gx2_xy[(v+i)*2+0] = (float)xs[s];
		gx2_xy[(v+i)*2+1] = (float)ys[s];
		gx2_uv[(v+i)*2+0] = gx2_uv[(v+i)*2+1] = 0.0f;
		gx2_col_put(v+i, rgbs[s] & 0xff, (rgbs[s] >> 8) & 0xff,
			(rgbs[s] >> 16) & 0xff);
	}
	if (sp && nv == 3)
		for (int i = 0; i < nv; i++)
			gx2_rec_claim(gx2_qd + (v+i)*32, 128),
			memcpy(gx2_qd + (v+i)*32, spq, 32*sizeof(float));
	if (shw)
		for (int i = 0; i < vn; i++)
			gx2_rec_claim(gx2_qd + (v+i)*32, 128),
			memcpy(gx2_qd + (v+i)*32,
			       (shw == 2 && i >= 3) ? spq2 : spq,
			       32*sizeof(float));
	if (msk >= 0)
		gx2_msk_qd_put(v, nv);
	if (shw == 2) {
		uint16_t *ix = &gx2_idx[gx2_ni];
		for (int i = 0; i < 6; i++) ix[i] = (uint16_t)(v + i);
	} else {
		gx2_emit_idx(v, nv, 1);
	}
	if (sp)
		vn = (nv += gx2_span_grow(&gx2_idx[gx2_ni], ni/3,
				    gx2_xy, gx2_uv,
				    (unsigned char *)gx2_col, gx2_qd,
				    v + nv, nv == 3 ? spq : NULL));
	gx2_nv += vn; gx2_ni += ni;
	gx2_st_polys++;
	return 1;
}
static int gx2_poly_gouraud(int nv, int32_t rgb1, int32_t rgb2,
                            int32_t rgb3, int32_t rgb4)
{
	if (!gx2_poly_gouraud_emit(nv, rgb1, rgb2, rgb3, rgb4)) {
		gx2_soft_fallback_gouraud(nv, rgb1, rgb2, rgb3, rgb4);
		return 0;
	}
	if (GX2_OR_TWIN(sSetMask || gx2_msk_clear_gap(nv))) {
		if (nv == 3) gx2_soft_drawPoly3G(rgb1, rgb2, rgb3);
		else gx2_soft_drawPoly4G(rgb1, rgb2, rgb3, rgb4);
		gx2_slots_poly_bbox(nv);
	}
	return 1;
}

static int gx2_poly_tex_emit(unsigned char *baseAddr, int nv, int gouraud)
{
	uint32_t *gpuData = (uint32_t *)baseAddr;
	const short xs[4] = {lx0,lx1,lx2,lx3};
	const short ys[4] = {ly0,ly1,ly2,ly3};
	int stride = gouraud ? 3 : 2;
	int clX = (GETLE32(&gpuData[2]) >> 12) & 0x3f0;
	int clY = (GETLE32(&gpuData[2]) >> 22) & 511;
	int nx0 = 255, ny0 = 255, nx1 = 0, ny1 = 0;
	int qus[4], qvs[4];
	uint32_t qcs[4];
	for (int i = 0; i < nv; i++) {
		uint32_t uvw = GETLE32(&gpuData[i * stride + 2]);
		int u = uvw & 0xff, vv = (uvw >> 8) & 0xff;
		qus[i] = u; qvs[i] = vv;
		if (gouraud) qcs[i] = GETLE32(&gpuData[i * stride]);
		if (u < nx0) nx0 = u; if (u + 1 > nx1) nx1 = u + 1;
		if (vv < ny0) ny0 = vv; if (vv + 1 > ny1) ny1 = vv + 1;
	}
	float qedges[32], qsh[8];
	int gsh = gouraud && nv == 4;
	int qw = !gx2_walks_off() &&
	         (nv == 4 ? gx2_quad_edges_i(xs, ys, qus, qvs,
	                 gsh ? qcs : NULL, qedges, gsh ? qsh : NULL)
	          : nv == 3 ? gx2_tri_edges(xs, ys, qus, qvs, qedges)
	          : 0);

	int ni = nv == 3 ? 3 : 6;
	int sp = qw && gx2_span();
	if (!gx2_room(nv + (sp ? ni : 0), ni)) return 0;
	void *tex = gx2_raw ? GX2_RAW_TEX
		: GlobalTextTP == 2 ? gx2_tex_lookup(0, 0, nx0, ny0, nx1, ny1)
		                    : gx2_tex_lookup(clX, clY, nx0, ny0, nx1, ny1);
	if (!tex) { gx2_st_texmiss++; gx2_mark_poly_bbox(nv); return 0; }
	gx2_op_pageoff = (GlobalTextAddrY << 11) + (GlobalTextAddrX << 1);
	gx2_op_bpp = GlobalTextTP;
	gx2_op_clutP = (clY << 10) + clX;
	gx2_op_tile = gx2_last_tile;
	gx2_op_qwalk = qw;
	gx2_op_span = sp;
	gx2_op_dith = (iDither != 0) && gouraud;
	if (gx2_op_dith && gx2_op_blend == 0) {
		const int off = 0;
		if (!off) {
			if (gx2_dith_neutral_clear(1, gx2_op_blend, nv, qcs) == 0) gx2_op_dith = 0;
		}
	}
	gx2_op_sfloor = gouraud && !gx2_smooth_on();
	gx2_op_shw = qw && gsh && !gx2_smooth_on();
	int shw = gx2_op_shw;
	gx2_op_spair = gouraud && qw && !bCheckMask && !DrawSemiTrans &&
	               !iDither && !gx2_smooth_on();
	int msk_pend = gx2_msk_pend; gx2_msk_pend = -1;
	int msk = (bCheckMask && !gx2_cmk_off && !qw)
		? (msk_pend >= 0 ? msk_pend : gx2_msk_snap_poly(xs, ys, nv))
		: -1;
	gx2_mf_msk = msk >= 0;
	int bpar = 0;
	if (nv == 4 && xs[0] == xs[2] && xs[1] == xs[3] &&
	    ys[0] == ys[1] && ys[2] == ys[3]) {
		uint32_t w0 = GETLE32(&gpuData[0 * stride + 2]);
		uint32_t w1 = GETLE32(&gpuData[1 * stride + 2]);
		uint32_t w2 = GETLE32(&gpuData[2 * stride + 2]);
		int du = (int)(w1 & 0xff) - (int)(w0 & 0xff);
		int dv = (int)((w2 >> 8) & 0xff) - (int)((w0 >> 8) & 0xff);
		int dx = xs[1] - xs[0], dy = ys[2] - ys[0];
		bpar = (du == dx || du == -dx) && (dv == dy || dv == -dy);
	}
	if (nv == 4 && !bpar && !qw && !sp && msk < 0 && gx2_quad_band() &&
	    gx2_quad_convex(xs, ys) && gx2_room(12, 18)) {
		float px[4], py[4], pu[4], pv[4], pr[4], pg[4], pb[4];
		for (int i = 0; i < 4; i++) {
			uint32_t uvw = GETLE32(&gpuData[i * stride + 2]);
			px[i] = (float)xs[i]; py[i] = (float)ys[i];
			pu[i] = (float)(uvw & 0xff);
			pv[i] = (float)((uvw >> 8) & 0xff);
			if (gouraud) {
				uint32_t c = GETLE32(&gpuData[i * stride]);
				pr[i] = c & 0xff; pg[i] = (c >> 8) & 0xff;
				pb[i] = (c >> 16) & 0xff;
			} else {
				pr[i] = g_m1; pg[i] = g_m2; pb[i] = g_m3;
			}
		}
		static const int per[4] = {0, 1, 3, 2};
		int top = 0, bot = 0;
		for (int i = 1; i < 4; i++) {
			if (py[per[i]] < py[per[top]]) top = i;
			if (py[per[i]] > py[per[bot]]) bot = i;
		}
		if (py[per[bot]] - py[per[top]] < 1e-3f)
			goto band_out;
		int ca[4], cb[4], na = 0, nb = 0;
		for (int i = top; ; i = (i + 1) & 3) {
			ca[na++] = per[i];
			if (i == bot) break;
		}
		for (int i = top; ; i = (i + 3) & 3) {
			cb[nb++] = per[i];
			if (i == bot) break;
		}
		float ym = 0.5f * (py[per[top]] + py[per[bot]]);
		float ea[6], eb[6];
		gx2_chain_at(ca, na, px, py, pu, pv, pr, pg, pb, ym, ea);
		gx2_chain_at(cb, nb, px, py, pu, pv, pr, pg, pb, ym, eb);
		const int *cl = ea[0] <= eb[0] ? ca : cb;
		const int *cr = ea[0] <= eb[0] ? cb : ca;
		int nl = ea[0] <= eb[0] ? na : nb;
		int nr = ea[0] <= eb[0] ? nb : na;
		float bys[4]; int nbk = 0;
		for (int i = 0; i < 4; i++) {
			float y = py[i]; int dup = 0;
			for (int j = 0; j < nbk; j++) if (bys[j] == y) dup = 1;
			if (!dup) bys[nbk++] = y;
		}
		for (int i = 1; i < nbk; i++)
			for (int j = i; j > 0 && bys[j] < bys[j - 1]; j--) {
				float t = bys[j]; bys[j] = bys[j - 1]; bys[j - 1] = t;
			}
		gx2_op_band = 1;
		if (!gx2_op_for(tex, 6 * (nbk - 1))) return 0;
		int v = gx2_nv, ni0 = 0;
		uint16_t *ix = &gx2_idx[gx2_ni];
		for (int k = 0; k + 1 < nbk; k++) {
			float yy[2] = { bys[k], bys[k + 1] };
			int b0 = v;
			for (int r = 0; r < 2; r++) {
				float L[6], R[6];
				gx2_chain_at(cl, nl, px, py, pu, pv, pr, pg, pb, yy[r], L);
				gx2_chain_at(cr, nr, px, py, pu, pv, pr, pg, pb, yy[r], R);
				for (int side = 0; side < 2; side++) {
					const float *E = side ? R : L;
					int vi = v++;
					gx2_xy[vi * 2 + 0] = E[0];
					gx2_xy[vi * 2 + 1] = yy[r];
					gx2_uv[vi * 2 + 0] = E[1] / 256.0f;
					gx2_uv[vi * 2 + 1] = E[2] / 256.0f;
					gx2_col_put(vi, (int)(E[3] + 0.5f),
						(int)(E[4] + 0.5f), (int)(E[5] + 0.5f));
					float *q = gx2_qd + vi * 32;
					gx2_rec_claim(q, 32);
					q[0] = L[0]; q[1] = R[0];
					q[2] = L[1]; q[3] = R[1];
					q[4] = L[2]; q[5] = R[2];
					q[6] = 0.0f; q[7] = 0.0f;
				}
			}
			ix[ni0++] = b0;     ix[ni0++] = b0 + 1; ix[ni0++] = b0 + 2;
			ix[ni0++] = b0 + 1; ix[ni0++] = b0 + 3; ix[ni0++] = b0 + 2;
		}
		gx2_nv = v; gx2_ni += ni0;
		gx2_st_polys++;
		return 1;
	}
band_out:;
	int qsub = nv == 4 && !qw && !sp && msk < 0 && gx2_quad_sub() &&
		   gx2_quad_convex(xs, ys) && gx2_room(9, 24);
	if (qsub) {
		if (!gx2_op_for(tex, 24)) return 0;
		int v = gx2_nv;
		float px[4], py[4], pu[4], pv[4], pr[4], pg[4], pb[4];
		for (int i = 0; i < 4; i++) {
			uint32_t uvw = GETLE32(&gpuData[i * stride + 2]);
			px[i] = (float)xs[i]; py[i] = (float)ys[i];
			pu[i] = (uvw & 0xff) / 256.0f;
			pv[i] = ((uvw >> 8) & 0xff) / 256.0f;
			if (gouraud) {
				uint32_t c = GETLE32(&gpuData[i * stride]);
				pr[i] = c & 0xff; pg[i] = (c >> 8) & 0xff;
				pb[i] = (c >> 16) & 0xff;
			} else {
				pr[i] = g_m1; pg[i] = g_m2; pb[i] = g_m3;
			}
		}
		#define QS_MID(a, b) (((a) + (b)) * 0.5f)
		#define QS_GRID(f, g) do { \
			g[0] = f[0]; g[1] = QS_MID(f[0], f[1]); g[2] = f[1]; \
			g[6] = f[2]; g[7] = QS_MID(f[2], f[3]); g[8] = f[3]; \
			g[3] = QS_MID(f[0], f[2]); g[5] = QS_MID(f[1], f[3]); \
			g[4] = QS_MID(g[1], g[7]); } while (0)
		float gx[9], gy[9], gu[9], gv[9], gr[9], gg[9], gb[9];
		QS_GRID(px, gx); QS_GRID(py, gy); QS_GRID(pu, gu);
		QS_GRID(pv, gv); QS_GRID(pr, gr); QS_GRID(pg, gg);
		QS_GRID(pb, gb);
		{ float cu, cv;
		  if (gx2_quad_walk_uv(px, py, pu, pv, gx[4], gy[4], &cu, &cv)) {
			gu[4] = cu; gv[4] = cv;
		  } }
		#undef QS_GRID
		#undef QS_MID
		for (int k = 0; k < 9; k++) {
			gx2_xy[(v+k)*2+0] = gx[k];
			gx2_xy[(v+k)*2+1] = gy[k];
			gx2_uv[(v+k)*2+0] = gu[k];
			gx2_uv[(v+k)*2+1] = gv[k];
			gx2_col_put(v+k, (int)(gr[k] + 0.5f),
				(int)(gg[k] + 0.5f), (int)(gb[k] + 0.5f));
		}
		uint16_t *ix = &gx2_idx[gx2_ni];
		int n = 0;
		for (int j = 0; j < 2; j++)
			for (int i = 0; i < 2; i++) {
				int a = v + j * 3 + i, b = a + 1,
				    c = a + 3, d = a + 4;
				ix[n++] = a; ix[n++] = b; ix[n++] = c;
				ix[n++] = b; ix[n++] = d; ix[n++] = c;
			}
		gx2_nv += 9; gx2_ni += 24;
		gx2_st_polys++;
		return 1;
	}
	if (!gx2_op_for(tex, ni)) return 0;
	int v = gx2_nv;
	for (int i = 0; i < nv; i++) {
		uint32_t uvw = GETLE32(&gpuData[i * stride + 2]);
		gx2_xy[(v+i)*2+0] = (float)xs[i];
		gx2_xy[(v+i)*2+1] = (float)ys[i];
		gx2_uv[(v+i)*2+0] = (uvw & 0xff) / 256.0f;
		gx2_uv[(v+i)*2+1] = ((uvw >> 8) & 0xff) / 256.0f;
		int cr, cg, cb;
		if (gouraud) {
			uint32_t c = GETLE32(&gpuData[i * stride]);
			cr = c & 0xff; cg = (c >> 8) & 0xff;
			cb = (c >> 16) & 0xff;
		} else {
			cr = g_m1; cg = g_m2; cb = g_m3;
		}
		gx2_col_put(v+i, cr, cg, cb);
	}
	if (qw)
		for (int i = 0; i < nv; i++)
			gx2_rec_claim(gx2_qd + (v + i) * 32, 128),
			memcpy(gx2_qd + (v + i) * 32, qedges, sizeof(qedges));
	if (shw)
		for (int i = 0; i < nv; i++)
			gx2_rec_claim(gx2_qs + (v + i) * 8, 32),
			memcpy(gx2_qs + (v + i) * 8, qsh, sizeof(qsh));
	if (msk >= 0)
		gx2_msk_qd_put(v, nv);
	gx2_emit_idx(v, nv, 0);
	if (sp) {
		int onv = nv;
		int gn = nv == 4
			? gx2_span_grow_quad(&gx2_idx[gx2_ni], gx2_xy, gx2_uv,
					     (unsigned char *)gx2_col, gx2_qd,
					     v + nv, qedges, GX2_SPAN_DELTA)
			: -1;
		nv += gn >= 0 ? gn :
			gx2_span_grow(&gx2_idx[gx2_ni], ni/3, gx2_xy, gx2_uv,
				      (unsigned char *)gx2_col, gx2_qd,
				      v + nv, qedges);
		if (shw)
			for (int i = onv; i < nv; i++)
				memcpy(gx2_qs + (v + i) * 8,
				       qsh, sizeof(qsh));
	}
	gx2_nv += nv; gx2_ni += ni;
	gx2_st_polys++;
	return 1;
}
static int gx2_poly_tex(unsigned char *baseAddr, int nv, int gouraud)
{
	if (!gx2_poly_tex_emit(baseAddr, nv, gouraud)) {
		if (gx2_op_tw) { gx2_tw_fb_emit++; gx2_op_tw = 0; }
		return 0;
	}
	if (GX2_OR_TWIN(sSetMask || gx2_msk_clear_gap(nv))) {
		if (gouraud) {
			if (nv == 3) gx2_soft_drawPoly3GT(baseAddr);
			else gx2_soft_drawPoly4GT(baseAddr);
		} else {
			if (nv == 3) gx2_soft_drawPoly3FT(baseAddr);
			else gx2_soft_drawPoly4FT(baseAddr);
		}
		gx2_slots_poly_bbox(nv);
	}
	return 1;
}

static void gx2_soft_fallback_flat(int nv, int32_t rgb)
{
	if (nv == 3) gx2_soft_drawPoly3F(rgb); else gx2_soft_drawPoly4F(rgb);
	gx2_mark_poly_bbox(nv);
}
static void gx2_soft_fallback_gouraud(int nv, int32_t r1, int32_t r2,
                                      int32_t r3, int32_t r4)
{
	if (nv == 3) gx2_soft_drawPoly3G(r1,r2,r3);
	else gx2_soft_drawPoly4G(r1,r2,r3,r4);
	gx2_mark_poly_bbox(nv);
}

static int gx2_soft_fast = -1;
static inline int gx2_soft_only(void)
{
	if (gx2_atlas || gx2_probe() > 0) return 0;
	if (gx2_soft_fast < 0)
		gx2_soft_fast = 1;
	return gx2_soft_fast;
}
#define GX2_SOFT_ONLY(call) do { if (gx2_soft_only()) { call; return; } } while (0)

static void DrawSoftwareSpriteTWin(unsigned char *baseAddr, int32_t w,
                                   int32_t h)
{
	GX2_SOFT_ONLY(gx2_soft_DrawSoftwareSpriteTWin(baseAddr, w, h));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	gx2_tr("twin", lx0, ly0, w, h, baseAddr[8]);
	gx2_soft_DrawSoftwareSpriteTWin(baseAddr, w, h);
	gx2_tex_invalidate(lx0 + PSXDisplay.DrawOffset.x,
			   ly0 + PSXDisplay.DrawOffset.y, w, h);
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}

static void DrawSoftwareSpriteMirror(unsigned char *baseAddr, int32_t w,
                                     int32_t h)
{
	GX2_SOFT_ONLY(gx2_soft_DrawSoftwareSpriteMirror(baseAddr, w, h));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	gx2_soft_DrawSoftwareSpriteMirror(baseAddr, w, h);
	gx2_tex_invalidate(lx0 + PSXDisplay.DrawOffset.x,
			   ly0 + PSXDisplay.DrawOffset.y, w, h);
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}

static int gx2_sprite_emit(unsigned char *baseAddr, short w, short h,
                           int32_t tx, int32_t ty)
{
	uint32_t *gpuData = (uint32_t *)baseAddr;
	int clX = (GETLE32(&gpuData[2]) >> 12) & 0x3f0;
	int clY = (GETLE32(&gpuData[2]) >> 22) & 511;
	void *tex = gx2_raw ? GX2_RAW_TEX
		: GlobalTextTP == 2
		? gx2_tex_lookup(0, 0, tx, ty, tx + w, ty + h)
		: gx2_tex_lookup(clX, clY, tx, ty, tx + w, ty + h);
	if (!tex) { gx2_st_texmiss++; return 0; }
	gx2_op_pageoff = (GlobalTextAddrY << 11) + (GlobalTextAddrX << 1);
	gx2_op_bpp = GlobalTextTP;
	gx2_op_clutP = (clY << 10) + clX;
	gx2_op_tile = gx2_last_tile;
	float x0 = lx0 + PSXDisplay.DrawOffset.x;
	float y0 = ly0 + PSXDisplay.DrawOffset.y;
	gx2_msk_pend = -1;
	int msk = (bCheckMask && !gx2_cmk_off)
		? gx2_msk_snap_bbox((int)floorf(x0), (int)floorf(y0),
		                    (int)ceilf(x0 + w), (int)ceilf(y0 + h))
		: -1;
	gx2_mf_msk = msk >= 0;
	if (!gx2_op_for(tex, 6)) return 0;
	int v = gx2_nv;
	const float xs[4] = {x0, x0 + w, x0, x0 + w};
	const float ys[4] = {y0, y0, y0 + h, y0 + h};
	int mu = usMirror & 0x1000, mv = usMirror & 0x2000;
	const float us[4] = {mu ? tx + w : tx, mu ? tx : tx + w,
	                     mu ? tx + w : tx, mu ? tx : tx + w};
	const float vs[4] = {mv ? ty + h : ty, mv ? ty + h : ty,
	                     mv ? ty : ty + h, mv ? ty : ty + h};
	int cr = g_m1, cg = g_m2, cb = g_m3;
	uint8_t va = (uint8_t)gx2_blend_alpha();
	for (int i = 0; i < 4; i++) {
		gx2_xy[(v+i)*2+0] = xs[i];
		gx2_xy[(v+i)*2+1] = ys[i];
		gx2_uv[(v+i)*2+0] = us[i] / 256.0f;
		gx2_uv[(v+i)*2+1] = vs[i] / 256.0f;
		GX2VertColor *c = &gx2_col[v+i];
		c->r = (uint8_t)cr; c->g = (uint8_t)cg;
		c->b = (uint8_t)cb; c->a = va;
	}
	if (msk >= 0)
		gx2_msk_qd_put(v, 4);
	gx2_emit_idx(v, 4, 0);
	gx2_nv += 4; gx2_ni += 6;
	gx2_st_polys++;
	gx2_tr("sprt-op", (int)xs[0], (int)ys[0], w, h, tx);
	return 1;
}

static void DrawSoftwareSprite(unsigned char *baseAddr, short w, short h,
                               int32_t tx, int32_t ty)
{
	GX2_SOFT_ONLY(gx2_soft_DrawSoftwareSprite(baseAddr, w, h, tx, ty));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	if (!gx2_take_flags(1, 0) || w <= 0 || h <= 0 || !gx2_room(4, 6)) {
		int emit = 0;
		if (bCheckMask && DrawSemiTrans && w > 0 && h > 0 &&
		    gx2_take_flags(1, 1) && gx2_room(4, 6)) {
			emit = gx2_sprite_emit(baseAddr, w, h, tx, ty);
		}
		gx2_tr("sprt-soft1", lx0, ly0, w, h, tx);
		gx2_soft_DrawSoftwareSprite(baseAddr, w, h, tx, ty);
		if (emit)
			gx2_slots_invalidate(lx0 + PSXDisplay.DrawOffset.x,
					     ly0 + PSXDisplay.DrawOffset.y,
					     w, h);
		else
			gx2_tex_invalidate(lx0 + PSXDisplay.DrawOffset.x,
					   ly0 + PSXDisplay.DrawOffset.y,
					   w, h);
		gx2_cyc_dispatch += wiiu_osticks_now() - _c0; return;
	}
	if (!gx2_sprite_emit(baseAddr, w, h, tx, ty)) {
		gx2_tr("sprt-soft2", lx0, ly0, w, h, tx);
		gx2_soft_DrawSoftwareSprite(baseAddr, w, h, tx, ty);
		gx2_tex_invalidate(lx0 + PSXDisplay.DrawOffset.x,
				   ly0 + PSXDisplay.DrawOffset.y, w, h);
		gx2_cyc_dispatch += wiiu_osticks_now() - _c0; return;
	}
	if (GX2_OR_TWIN(sSetMask ||
	    gx2_fill_masked(lx0 + PSXDisplay.DrawOffset.x,
			    ly0 + PSXDisplay.DrawOffset.y,
			    lx0 + PSXDisplay.DrawOffset.x + w,
			    ly0 + PSXDisplay.DrawOffset.y + h))) {
		gx2_soft_DrawSoftwareSprite(baseAddr, w, h, tx, ty);
		gx2_slots_invalidate(lx0 + PSXDisplay.DrawOffset.x,
				     ly0 + PSXDisplay.DrawOffset.y, w, h);
	}
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}

extern int wiiu_gx2gpu_bias(void);
#define GX2_BIAS_XY(bx, by) \
	const int _gb = wiiu_gx2gpu_bias(); \
	const float bx = _gb ? 0.5f - GX2_EDGE_EPS : 0.0f; \
	const float by = _gb ? -0.5f + GX2_EDGE_EPS : 0.0f

static void gx2_line_px(int px, int py, unsigned p15)
{
	GX2_BIAS_XY(BX, BY);
	int v = gx2_nv;
	float xa = px + BX, xb = px + 1.0f + BX;
	float ya = py + BY, yb = py + 1.0f + BY;
	int r8 = (p15 & 31) << 3,
	    g8 = ((p15 >> 5) & 31) << 3,
	    b8 = ((p15 >> 10) & 31) << 3;
	gx2_xy[(v+0)*2+0] = xa; gx2_xy[(v+0)*2+1] = ya;
	gx2_xy[(v+1)*2+0] = xa; gx2_xy[(v+1)*2+1] = yb;
	gx2_xy[(v+2)*2+0] = xb; gx2_xy[(v+2)*2+1] = ya;
	gx2_xy[(v+3)*2+0] = xb; gx2_xy[(v+3)*2+1] = yb;
	for (int i = 0; i < 4; i++) {
		gx2_uv[(v+i)*2+0] = gx2_uv[(v+i)*2+1] = 0.0f;
		gx2_col_put(v+i, r8, g8, b8);
	}
	gx2_emit_idx(v, 4, 0);
	gx2_nv += 4; gx2_ni += 6;
	gx2_st_polys++;
}

static void gx2_line_emit_shade(int32_t rgb0, int32_t rgb1)
{
	int x0 = lx0, y0 = ly0, x1 = lx1, y1 = ly1;
	int dx = x1 - x0, dy = y1 - y0;
	uint32_t r0, g0, b0, r1, g1, b1;
	int32_t dr, dg, db;

	if (x0 > drawW && x1 > drawW) return;
	if (y0 > drawH && y1 > drawH) return;
	if (x0 < drawX && x1 < drawX) return;
	if (y0 < drawY && y1 < drawY) return;

	r0 = rgb0 & 0x00ff0000; g0 = (rgb0 & 0xff00) << 8; b0 = (rgb0 & 0xff) << 16;
	r1 = rgb1 & 0x00ff0000; g1 = (rgb1 & 0xff00) << 8; b1 = (rgb1 & 0xff) << 16;

	if (dx == 0) {
		if (dy < 0) {
			int t; t = y0; y0 = y1; y1 = t;
			uint32_t u; u = r0; r0 = r1; r1 = u; u = g0; g0 = g1; g1 = u;
			u = b0; b0 = b1; b1 = u;
			dy = y1 - y0;
		}
		if (dy > 0) { dr = ((int32_t)r1 - (int32_t)r0) / dy;
			dg = ((int32_t)g1 - (int32_t)g0) / dy;
			db = ((int32_t)b1 - (int32_t)b0) / dy; }
		else { dr = r1 - r0; dg = g1 - g0; db = b1 - b0; }
		if (y0 < drawY) {
			r0 += dr * (drawY - y0); g0 += dg * (drawY - y0);
			b0 += db * (drawY - y0); y0 = drawY;
		}
		if (y1 > drawH) y1 = drawH;
		for (int y = y0; y <= y1; y++) {
			gx2_line_px(x0, y, ((r0 >> 9) & 0x7c00) |
				((g0 >> 14) & 0x3e0) | ((b0 >> 19) & 0x1f));
			r0 += dr; g0 += dg; b0 += db;
		}
	} else if (dy == 0) {
		if (dx < 0) {
			int t; t = x0; x0 = x1; x1 = t;
			uint32_t u; u = r0; r0 = r1; r1 = u; u = g0; g0 = g1; g1 = u;
			u = b0; b0 = b1; b1 = u;
			dx = x1 - x0;
		}
		if (dx > 0) { dr = ((int32_t)r1 - (int32_t)r0) / dx;
			dg = ((int32_t)g1 - (int32_t)g0) / dx;
			db = ((int32_t)b1 - (int32_t)b0) / dx; }
		else { dr = r1 - r0; dg = g1 - g0; db = b1 - b0; }
		if (x0 < drawX) {
			r0 += dr * (drawX - x0); g0 += dg * (drawX - x0);
			b0 += db * (drawX - x0); x0 = drawX;
		}
		if (x1 > drawW) x1 = drawW;
		for (int x = x0; x <= x1; x++) {
			gx2_line_px(x, y0, ((r0 >> 9) & 0x7c00) |
				((g0 >> 14) & 0x3e0) | ((b0 >> 19) & 0x1f));
			r0 += dr; g0 += dg; b0 += db;
		}
	} else {
		int majx, maj, mn, sy, d, iM, iB;
		if (dx < 0) {
			int t; t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t;
			uint32_t u; u = r0; r0 = r1; r1 = u; u = g0; g0 = g1; g1 = u;
			u = b0; b0 = b1; b1 = u;
			dx = x1 - x0; dy = y1 - y0;
		}
		sy = dy < 0 ? -1 : 1;
		majx = (sy > 0 ? dy : -dy) <= dx;
		maj = majx ? dx : (sy > 0 ? dy : -dy);
		mn  = majx ? (sy > 0 ? dy : -dy) : dx;
		dr = ((int32_t)r1 - (int32_t)r0) / maj;
		dg = ((int32_t)g1 - (int32_t)g0) / maj;
		db = ((int32_t)b1 - (int32_t)b0) / maj;
		d = 2 * mn - maj; iM = 2 * mn; iB = 2 * (mn - maj);
		if (x0 >= drawX && x0 < drawW && y0 >= drawY && y0 < drawH)
			gx2_line_px(x0, y0, ((r0 >> 9) & 0x7c00) |
				((g0 >> 14) & 0x3e0) | ((b0 >> 19) & 0x1f));
		while (majx ? (x0 < x1) : (y0 != y1)) {
			if (d <= 0) d += iM;
			else { d += iB; if (majx) y0 += sy; else x0++; }
			if (majx) x0++; else y0 += sy;
			r0 += dr; g0 += dg; b0 += db;
			if (x0 >= drawX && x0 < drawW && y0 >= drawY && y0 < drawH)
				gx2_line_px(x0, y0, ((r0 >> 9) & 0x7c00) |
					((g0 >> 14) & 0x3e0) | ((b0 >> 19) & 0x1f));
		}
	}
}
static void gx2_line_emit(int32_t c0, int32_t c1)
{
	float dx = (float)(lx1 - lx0), dy = (float)(ly1 - ly0);
	float xs[4], ys[4];
	int rev = 0;
	const float LE = 1.0f / 128.0f;
	GX2_BIAS_XY(BX, BY);
	if (c0 != c1) {
		gx2_line_emit_shade(c0, c1);
		goto tail;
	}
	if (fabsf(dx) >= fabsf(dy)) {
		float m = dx ? dy / dx : 0.f;
		float s = m < 0.f ? -1.f : 1.f;
		float xa, xb, ya, yb;
		if (lx0 <= lx1) {
			xa = lx0 + BX; xb = lx1 + 1.0f + BX;
			ya = ly0 - m * 0.5f - s * LE + BY;
			yb = ly1 + m * 0.5f - s * LE + BY;
		} else {
			rev = 1;
			xa = lx1 + BX; xb = lx0 + 1.0f + BX;
			ya = ly1 - m * 0.5f - s * LE + BY;
			yb = ly0 + m * 0.5f - s * LE + BY;
		}
		xs[0] = xa; ys[0] = ya;
		xs[1] = xa; ys[1] = ya + 1.0f;
		xs[2] = xb; ys[2] = yb;
		xs[3] = xb; ys[3] = yb + 1.0f;
	} else {
		float m = dx / dy;
		float xa, xb, ya, yb;
		if (ly0 <= ly1) {
			xa = lx0 - m * 0.5f + BX - LE;
			xb = lx1 + m * 0.5f + BX - LE;
			ya = ly0 + BY; yb = ly1 + 1.0f + BY;
		} else {
			rev = 1;
			xa = lx1 - m * 0.5f + BX - LE;
			xb = lx0 + m * 0.5f + BX - LE;
			ya = ly1 + BY; yb = ly0 + 1.0f + BY;
		}
		xs[0] = xa; ys[0] = ya;
		xs[1] = xa + 1.0f; ys[1] = ya;
		xs[2] = xb; ys[2] = yb;
		xs[3] = xb + 1.0f; ys[3] = yb;
	}
	int v = gx2_nv;
	if (rev) { int32_t t = c0; c0 = c1; c1 = t; }
	for (int i = 0; i < 4; i++) {
		gx2_xy[(v+i)*2+0] = xs[i];
		gx2_xy[(v+i)*2+1] = ys[i];
		gx2_uv[(v+i)*2+0] = gx2_uv[(v+i)*2+1] = 0.0f;
	}
	gx2_col_put(v+0, c0 & 0xff, (c0 >> 8) & 0xff, (c0 >> 16) & 0xff);
	gx2_col_put(v+1, c0 & 0xff, (c0 >> 8) & 0xff, (c0 >> 16) & 0xff);
	gx2_col_put(v+2, c1 & 0xff, (c1 >> 8) & 0xff, (c1 >> 16) & 0xff);
	gx2_col_put(v+3, c1 & 0xff, (c1 >> 8) & 0xff, (c1 >> 16) & 0xff);
	gx2_emit_idx(v, 4, 0);
	gx2_nv += 4; gx2_ni += 6;
	gx2_st_polys++;
tail:
	if (GX2_OR_TWIN(sSetMask ||
	    gx2_fill_masked(lx0 < lx1 ? lx0 : lx1,
			ly0 < ly1 ? ly0 : ly1,
			(lx0 > lx1 ? lx0 : lx1) + 1,
			(ly0 > ly1 ? ly0 : ly1) + 1))) {
		if (c0 == c1) gx2_soft_DrawSoftwareLineFlat(c0);
		else gx2_soft_DrawSoftwareLineShade(c0, c1);
		gx2_slots_invalidate(lx0 < lx1 ? lx0 : lx1,
			ly0 < ly1 ? ly0 : ly1,
			(lx0 > lx1 ? lx0 - lx1 : lx1 - lx0) + 1,
			(ly0 > ly1 ? ly0 - ly1 : ly1 - ly0) + 1);
	}
}

static void DrawSoftwareLineFlat(int32_t rgb)
{
	GX2_SOFT_ONLY(gx2_soft_DrawSoftwareLineFlat(rgb));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	if (gx2_take_untex() && gx2_room(4, 6) && gx2_op_for(NULL, 6))
		gx2_line_emit(rgb, rgb);
	else {
		gx2_soft_DrawSoftwareLineFlat(rgb);
		gx2_tex_invalidate(lx0 < lx1 ? lx0 : lx1,
			ly0 < ly1 ? ly0 : ly1,
			(lx0 > lx1 ? lx0 - lx1 : lx1 - lx0) + 1,
			(ly0 > ly1 ? ly0 - ly1 : ly1 - ly0) + 1);
	}
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}

static void DrawSoftwareLineShade(int32_t rgb0, int32_t rgb1)
{
	GX2_SOFT_ONLY(gx2_soft_DrawSoftwareLineShade(rgb0, rgb1));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	int adx = lx1 > lx0 ? lx1 - lx0 : lx0 - lx1;
	int ady = ly1 > ly0 ? ly1 - ly0 : ly0 - ly1;
	int np = (rgb0 != rgb1 ? (adx > ady ? adx : ady) + 1 : 1);
	GX2Op *op;
	int ni0 = gx2_ni;
	if (gx2_take_untex() && gx2_room(4 * np, 6 * np) &&
	    (op = gx2_op_for(NULL, 6 * np))) {
		gx2_line_emit(rgb0, rgb1);
		op->icount -= 6 * np - (gx2_ni - ni0);
	} else {
		gx2_soft_DrawSoftwareLineShade(rgb0, rgb1);
		gx2_tex_invalidate(lx0 < lx1 ? lx0 : lx1,
			ly0 < ly1 ? ly0 : ly1,
			(lx0 > lx1 ? lx0 - lx1 : lx1 - lx0) + 1,
			(ly0 > ly1 ? ly0 - ly1 : ly1 - ly0) + 1);
	}
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}

static void FillSoftwareArea(short x0, short y0, short x1, short y1,
                             unsigned short col)
{
	gx2_soft_FillSoftwareArea(x0, y0, x1, y1, col);
	gx2_tr("fill", x0, y0, x1, y1, col);
	if (gx2_r_enabled > 0) {
		extern char interlacedMode;
		const int rowskip = interlacedMode && PSXDisplay.Interlaced &&
		                    !PSXDisplay.Disabled;
		gx2_fr_pend = gx2_fillrow_on() > 0 && !rowskip;
		if (!gx2_fr_pend && x1 > x0 && y1 > y0) gx2_fr_full++;
		gx2_tex_invalidate_full(x0, y0, x1 - x0, y1 - y0);
		gx2_fr_pend = 0;
	}
}
static int gx2_fill_masked(int x0, int y0, int x1, int y1)
{
	extern unsigned short *psxVuw;
	if (x1 > drawW + 1) x1 = drawW + 1;
	if (y1 > drawH + 1) y1 = drawH + 1;
	if (x0 < drawX) x0 = drawX;
	if (y0 < drawY) y0 = drawY;
	if (x1 > 1024) x1 = 1024;
	if (y1 > 512) y1 = 512;
	return gx2_mask_scan_fast(psxVuw, x0, y0, x1, y1);
}
static void FillSoftwareAreaTrans(short x0, short y0, short x1, short y1,
                                  unsigned short col)
{
	extern char interlacedMode;
	const int rowskip = interlacedMode && PSXDisplay.Interlaced &&
	                    !PSXDisplay.Disabled;
	int _m = (gx2_r_enabled > 0 && bCheckMask && !rowskip) ?
	         gx2_fill_masked(x0, y0, x1, y1) : 0;
	gx2_soft_FillSoftwareAreaTrans(x0, y0, x1, y1, col);
	gx2_tr("fillT", x0, y0, x1, y1, col);
	if (gx2_r_enabled > 0) {
		int emit = 0;
		int _tf = 0, _rm = 0, _of = 0;
		if (!rowskip &&
		    (_tf = gx2_take_untex_f(1)) && (_rm = gx2_room(4, 6))) {
			emit = !bCheckMask;
			if (!emit && !_m) {
				gx2_cmk_off = 1;
				emit = 1;
			}
			if (emit) {
				gx2_op_rect = !DrawSemiTrans;
				emit = (_of = gx2_op_for(NULL, 6)) != NULL;
				gx2_op_rect = 0;
				if (emit && !DrawSemiTrans) {
					GX2Op *rop = &gx2_ops[gx2_nops - 1];
					int rx = x0, ry = y0, rw = x1 - x0, rh = y1 - y0;
					gx2_clip_drawarea(&rx, &ry, &rw, &rh);
					if (rw < 0) rw = 0;
					if (rh < 0) rh = 0;
					rop->sx = rx | ((rx + rw) << 16);
					rop->sy = ry | ((ry + rh) << 16);
					rop->cpy_off = (int)((col & 0x7fff) |
						(sSetMask ? 0x8000 : 0));
				}
			}
			gx2_cmk_off = 0;
		}
		if (emit) {
			int v = gx2_nv;
			const float xs[4] = {(float)x0, (float)x1,
			                     (float)x1, (float)x0};
			const float ys[4] = {(float)y0, (float)y0,
			                     (float)y1, (float)y1};
			int r = (col & 31) << 3;
			int g = ((col >> 5) & 31) << 3;
			int b = ((col >> 10) & 31) << 3;
			for (int i = 0; i < 4; i++) {
				gx2_xy[(v+i)*2+0] = xs[i];
				gx2_xy[(v+i)*2+1] = ys[i];
				gx2_uv[(v+i)*2+0] = gx2_uv[(v+i)*2+1] = 0.0f;
				gx2_col_put(v+i, r, g, b);
			}
			gx2_emit_idx(v, 4, 0);
			gx2_nv += 4; gx2_ni += 6;
			gx2_slots_invalidate(x0, y0, x1 - x0, y1 - y0);
			{
				int sx = x0, sy = y0, sw = x1 - x0, sh = y1 - y0;
				gx2_clip_drawarea(&sx, &sy, &sw, &sh);
				gx2_vwr_sync_rect(sx, sy, sw, sh);
			}
			return;
		}
		int x = x0, y = y0, w = x1 - x0, h = y1 - y0;
		gx2_clip_drawarea(&x, &y, &w, &h);
		if (w > 0 && h > 0)
			gx2_tex_invalidate_full(x, y, w, h);
	}
}

static int gx2_cm_emit_ok(int nv, int ni)
{
	return bCheckMask && DrawSemiTrans &&
	    gx2_take_flags(0, 1) && gx2_room(nv, ni);
}
static void drawPoly3F(int32_t rgb)
{
	GX2_SOFT_ONLY(gx2_soft_drawPoly3F(rgb));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	if (gx2_take_untex()) { gx2_poly_flat(3, rgb); }
	else {
	gx2_msk_pend = (bCheckMask && DrawSemiTrans)
		? gx2_msk_snap_lx(3) : -1;
	gx2_soft_drawPoly3F(rgb);
	int emit = 0;
	if (gx2_cm_emit_ok(3, 3))
		emit = gx2_poly_flat_emit(3, rgb);
	gx2_msk_pend = -1;
		if (emit) gx2_slots_poly_bbox(3);
		else gx2_mark_poly_bbox(3);
	}
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}
static void drawPoly4F(int32_t rgb)
{
	GX2_SOFT_ONLY(gx2_soft_drawPoly4F(rgb));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	if (gx2_take_untex()) { gx2_poly_flat(4, rgb); }
	else {
	gx2_msk_pend = (bCheckMask && DrawSemiTrans)
		? gx2_msk_snap_lx(4) : -1;
	gx2_soft_drawPoly4F(rgb);
	int emit = 0;
	if (gx2_cm_emit_ok(4, 6))
		emit = gx2_poly_flat_emit(4, rgb);
	gx2_msk_pend = -1;
		if (emit) gx2_slots_poly_bbox(4);
		else gx2_mark_poly_bbox(4);
	}
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}
static void drawPoly3G(int32_t rgb1, int32_t rgb2, int32_t rgb3)
{
	GX2_SOFT_ONLY(gx2_soft_drawPoly3G(rgb1, rgb2, rgb3));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	if (gx2_take_untex()) { gx2_poly_gouraud(3, rgb1, rgb2, rgb3, 0); }
	else {
	gx2_msk_pend = (bCheckMask && DrawSemiTrans)
		? gx2_msk_snap_lx(3) : -1;
	gx2_soft_drawPoly3G(rgb1, rgb2, rgb3);
	int emit = 0;
	if (gx2_cm_emit_ok(3, 3))
		emit = gx2_poly_gouraud_emit(3, rgb1, rgb2, rgb3, 0);
	gx2_msk_pend = -1;
		if (emit) gx2_slots_poly_bbox(3);
		else gx2_mark_poly_bbox(3);
	}
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}
static void drawPoly4G(int32_t rgb1, int32_t rgb2, int32_t rgb3, int32_t rgb4)
{
	GX2_SOFT_ONLY(gx2_soft_drawPoly4G(rgb1, rgb2, rgb3, rgb4));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	if (gx2_take_untex()) { gx2_poly_gouraud(4, rgb1, rgb2, rgb3, rgb4); }
	else {
	gx2_msk_pend = (bCheckMask && DrawSemiTrans)
		? gx2_msk_snap_lx(4) : -1;
	gx2_soft_drawPoly4G(rgb1, rgb2, rgb3, rgb4);
	int emit = 0;
	if (gx2_cm_emit_ok(4, 6))
		emit = gx2_poly_gouraud_emit(4, rgb1, rgb2, rgb3, rgb4);
	gx2_msk_pend = -1;
		if (emit) gx2_slots_poly_bbox(4);
		else gx2_mark_poly_bbox(4);
	}
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}
static void drawPoly3FT(unsigned char *baseAddr)
{
	GX2_SOFT_ONLY(gx2_soft_drawPoly3FT(baseAddr));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	if (gx2_notex_off == 0 && gx2_take() && gx2_poly_tex(baseAddr, 3, 0))
		{ gx2_cyc_dispatch += wiiu_osticks_now() - _c0; return; }
	gx2_msk_pend = (bCheckMask && DrawSemiTrans)
		? gx2_msk_snap_lx(3) : -1;
	gx2_soft_drawPoly3FT(baseAddr);
	int emit = 0;
	if (gx2_notex_off == 0 && gx2_cm_emit_ok(3, 3))
		emit = gx2_poly_tex_emit(baseAddr, 3, 0);
	gx2_msk_pend = -1;
	if (emit) gx2_slots_poly_bbox(3);
	else gx2_mark_poly_bbox(3);
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}
static void drawPoly4FT(unsigned char *baseAddr)
{
	GX2_SOFT_ONLY(gx2_soft_drawPoly4FT(baseAddr));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	if (gx2_notex_off == 0 && gx2_take() && gx2_poly_tex(baseAddr, 4, 0))
		{ gx2_cyc_dispatch += wiiu_osticks_now() - _c0; return; }
	gx2_msk_pend = (bCheckMask && DrawSemiTrans)
		? gx2_msk_snap_lx(4) : -1;
	gx2_soft_drawPoly4FT(baseAddr);
	int emit = 0;
	if (gx2_notex_off == 0 && gx2_cm_emit_ok(4, 6))
		emit = gx2_poly_tex_emit(baseAddr, 4, 0);
	gx2_msk_pend = -1;
	if (emit) gx2_slots_poly_bbox(4);
	else gx2_mark_poly_bbox(4);
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}
static void drawPoly3GT(unsigned char *baseAddr)
{
	GX2_SOFT_ONLY(gx2_soft_drawPoly3GT(baseAddr));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	if (gx2_notex_off == 0 && gx2_take() && gx2_poly_tex(baseAddr, 3, 1))
		{ gx2_cyc_dispatch += wiiu_osticks_now() - _c0; return; }
	gx2_msk_pend = (bCheckMask && DrawSemiTrans)
		? gx2_msk_snap_lx(3) : -1;
	gx2_soft_drawPoly3GT(baseAddr);
	int emit = 0;
	if (gx2_notex_off == 0 && gx2_cm_emit_ok(3, 3))
		emit = gx2_poly_tex_emit(baseAddr, 3, 1);
	gx2_msk_pend = -1;
	if (emit) gx2_slots_poly_bbox(3);
	else gx2_mark_poly_bbox(3);
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}
static void drawPoly4GT(unsigned char *baseAddr)
{
	GX2_SOFT_ONLY(gx2_soft_drawPoly4GT(baseAddr));
	extern unsigned long long wiiu_osticks_now(void);
	unsigned long long _c0 = wiiu_osticks_now();
	if (gx2_notex_off == 0 && gx2_take() && gx2_poly_tex(baseAddr, 4, 1))
		{ gx2_cyc_dispatch += wiiu_osticks_now() - _c0; return; }
	gx2_msk_pend = (bCheckMask && DrawSemiTrans)
		? gx2_msk_snap_lx(4) : -1;
	gx2_soft_drawPoly4GT(baseAddr);
	int emit = 0;
	if (gx2_notex_off == 0 && gx2_cm_emit_ok(4, 6))
		emit = gx2_poly_tex_emit(baseAddr, 4, 1);
	gx2_msk_pend = -1;
	if (emit) gx2_slots_poly_bbox(4);
	else gx2_mark_poly_bbox(4);
	gx2_cyc_dispatch += wiiu_osticks_now() - _c0;
}
