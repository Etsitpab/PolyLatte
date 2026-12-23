/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <string.h>
#include "wiiu_paths.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <SDL2/SDL.h>
#include <coreinit/time.h>
#include <coreinit/cache.h>
#include <coreinit/codegen.h>
#include <gx2/surface.h>
#include "wiiu_padseat_api.h"
#include "wiiu_padlay_api.h"
#include "gctypes.h"
#include "wiiu_menu_debounce.h"
#include "wiiu_menu_font.h"

extern int SysPrintf(const char *fmt, ...);
#ifndef DEVLOG
#define DEVLOG(...) ((void)0)
#endif
extern volatile int wiiu_state_request;
extern volatile int wiiu_shot_request;
extern void savestates_select_slot(unsigned int s);
extern void wiiu_lightrec_set_interp(int on);
extern int  wiiu_lightrec_get_interp(void);
extern void wiiu_menu_swap_next(void);
extern int  wiiu_menu_disc_count(void);
extern int  wiiu_menu_disc_index(void);
extern char CdromId[];
extern void psxReset(void);
extern int  stop;
extern volatile int wiiu_exit_menu_req;

extern int  wiiu_games_scan(void);
extern int  wiiu_games_count(void);
extern int  wiiu_games_total(void);
extern int  wiiu_games_current(void);
extern const char *wiiu_games_name(int i);
extern int  wiiu_menu_game_boot(int idx);

#define BTN_SELECT   0x0001
#define BTN_L3       0x0002
#define BTN_R3       0x0004
#define BTN_START    0x0008
#define BTN_UP       0x0010
#define BTN_RIGHT    0x0020
#define BTN_DOWN     0x0040
#define BTN_LEFT     0x0080
#define BTN_L2       0x0100
#define BTN_R2       0x0200
#define BTN_L1       0x0400
#define BTN_R1       0x0800
#define BTN_TRIANGLE 0x1000
#define BTN_CIRCLE   0x2000
#define BTN_CROSS    0x4000
#define BTN_SQUARE   0x8000

#define MENU_OPEN_MASK (BTN_SELECT | BTN_START)

static int s_cw = 0, s_ch = 0;

#define PK_ARGB 0
#define PK_RGBA 1
static int s_pack = PK_ARGB;

static void blend_over(uint32_t *d, uint32_t col, unsigned cov) {
	unsigned sa = ((col >> 24) * cov) / 255;
	if (!sa) return;
	uint32_t dv = *d;
	unsigned sr = col & 0xff, sg = (col >> 8) & 0xff, sb = (col >> 16) & 0xff;
	unsigned da, dr, dg, db;
	if (s_pack == PK_RGBA) {
		dr = dv >> 24; dg = (dv >> 16) & 0xff;
		db = (dv >> 8) & 0xff; da = dv & 0xff;
	} else {
		da = dv >> 24; dr = (dv >> 16) & 0xff;
		dg = (dv >> 8) & 0xff; db = dv & 0xff;
	}
	unsigned orr, og, ob, oa;
	if (sa == 255 || da == 0) {
		orr = sr; og = sg; ob = sb; oa = sa;
	} else {
		unsigned inv = 255 - sa;
		oa = sa + (da * inv) / 255;
		orr = (sr * sa + dr * da * inv / 255) / oa;
		og  = (sg * sa + dg * da * inv / 255) / oa;
		ob  = (sb * sa + db * da * inv / 255) / oa;
	}
	*d = s_pack == PK_RGBA
		? ((orr & 0xff) << 24) | ((og & 0xff) << 16) |
		  ((ob & 0xff) << 8) | (oa & 0xff)
		: ((oa & 0xff) << 24) | ((orr & 0xff) << 16) |
		  ((og & 0xff) << 8) | (ob & 0xff);
}

static float rr_dist(float px, float py, float cx, float cy,
		     float hw, float hh, float r) {
	float qx = fabsf(px - cx) - (hw - r);
	float qy = fabsf(py - cy) - (hh - r);
	if (qx > 0 && qy > 0) return sqrtf(qx * qx + qy * qy) - r;
	return (qx > qy ? qx : qy) - r;
}
static unsigned cov_of(float d) {
	float c = 0.5f - d;
	return c <= 0 ? 0 : c >= 1 ? 255 : (unsigned)(c * 255.f + 0.5f);
}

static void shape(uint32_t *pix, int pitch, float x, float y, float w,
		  float h, float r, float t, uint32_t col) {
	if (w <= 0 || h <= 0) return;
	if (r > h / 2) r = h / 2;
	if (r > w / 2) r = w / 2;
	float cx = x + w / 2, cy = y + h / 2, hw = w / 2, hh = h / 2;
	float ri = r - t > 0 ? r - t : 0;
	int x0 = (int)floorf(x) - 1, x1 = (int)ceilf(x + w) + 1;
	int y0 = (int)floorf(y) - 1, y1 = (int)ceilf(y + h) + 1;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > s_cw) x1 = s_cw;
	if (y1 > s_ch) y1 = s_ch;
	int band = (int)ceilf(r + t) + 2;
	int a2 = (int)ceilf(cx - (hw - r) + 1.f), b2 = (int)floorf(cx + (hw - r) - 1.f);
	if (a2 < x0) a2 = x0;
	if (b2 > x1) b2 = x1;
	enum { SIDE_MAX = 160 };
	unsigned char sideL[SIDE_MAX], sideR[SIDE_MAX];
	int side_ok = band < SIDE_MAX;
	if (side_ok) {
		for (int k = 0; k < band; k++) {
			for (int sd = 0; sd < 2; sd++) {
				int px = sd ? (int)(x + w - band) + k : x0 + k;
				float fx = px + 0.5f;
				unsigned c = cov_of(rr_dist(fx, cy, cx, cy, hw, hh, r));
				if (c && t > 0)
					c = c * (255 - cov_of(rr_dist(fx, cy, cx, cy,
						hw - t, hh - t, ri))) / 255;
				(sd ? sideR : sideL)[k] = (unsigned char)c;
			}
		}
	}
	int sideR0 = (int)(x + w - band);
	for (int py = y0; py < y1; py++) {
		float fy = py + 0.5f;
		int edge_row = fy < y + band || fy > y + h - band;
		int a = x0, b = x1;
		if (!edge_row) {
			a = (int)(x + band); b = (int)(x + w - band);
			if (a < x0) a = x0;
			if (b > x1) b = x1;
		}
		for (int px = x0; px < x1; px++) {
			if (!edge_row && px >= a && px < b) {
				if (t > 0) { px = b - 1; continue; }
				uint32_t *d = &pix[py * pitch + px], *e = &pix[py * pitch + b];
				uint32_t last_in = *d, last_out;
				blend_over(d, col, 255);
				last_out = *d;
				for (d++; d < e; d++) {
					if (*d == last_in) { *d = last_out; continue; }
					last_in = *d;
					blend_over(d, col, 255);
					last_out = *d;
				}
				px = b - 1;
				continue;
			}
			if (edge_row && px == a2 && b2 > a2 + 1) {
				float fx = (a2 + b2) * 0.5f;
				unsigned c = cov_of(rr_dist(fx, fy, cx, cy, hw, hh, r));
				if (c && t > 0)
					c = c * (255 - cov_of(rr_dist(fx, fy, cx, cy,
						hw - t, hh - t, ri))) / 255;
				if (c) {
					uint32_t *d = &pix[py * pitch + a2], *e = &pix[py * pitch + b2];
					uint32_t last_in = *d, last_out;
					blend_over(d, col, c);
					last_out = *d;
					for (d++; d < e; d++) {
						if (*d == last_in) { *d = last_out; continue; }
						last_in = *d;
						blend_over(d, col, c);
						last_out = *d;
					}
				}
				px = b2 - 1;
				continue;
			}
			if (!edge_row && side_ok) {
				unsigned c = 0;
				if (px - x0 < band && px - x0 >= 0) c = sideL[px - x0];
				else if (px >= sideR0 && px - sideR0 < band) c = sideR[px - sideR0];
				else goto sdf;
				if (c) blend_over(&pix[py * pitch + px], col, c);
				continue;
			}
		sdf:;
			float fx = px + 0.5f;
			unsigned c = cov_of(rr_dist(fx, fy, cx, cy, hw, hh, r));
			if (c && t > 0)
				c = c * (255 - cov_of(rr_dist(fx, fy, cx, cy,
					hw - t, hh - t, ri))) / 255;
			if (c) blend_over(&pix[py * pitch + px], col, c);
		}
	}
}
static void fill_rr(uint32_t *pix, int pitch, float x, float y, float w,
		    float h, float r, uint32_t col) {
	shape(pix, pitch, x, y, w, h, r, 0, col);
}
static void ring_rr(uint32_t *pix, int pitch, float x, float y, float w,
		    float h, float r, float t, uint32_t col) {
	shape(pix, pitch, x, y, w, h, r, t, col);
}
static void fill_circle(uint32_t *pix, int pitch, float cx, float cy,
			float d, uint32_t col) {
	shape(pix, pitch, cx - d / 2, cy - d / 2, d, d, d / 2, 0, col);
}

static void line_aa(uint32_t *pix, int pitch, float ax, float ay,
		    float bx, float by, float th, uint32_t col) {
	float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
	int x0 = (int)floorf((ax < bx ? ax : bx) - th) - 1;
	int x1 = (int)ceilf((ax > bx ? ax : bx) + th) + 1;
	int y0 = (int)floorf((ay < by ? ay : by) - th) - 1;
	int y1 = (int)ceilf((ay > by ? ay : by) + th) + 1;
	for (int py = y0; py < y1; py++) {
		if (py < 0 || py >= s_ch) continue;
		for (int px = x0; px < x1; px++) {
			if (px < 0 || px >= s_cw) continue;
			float fx = px + 0.5f - ax, fy = py + 0.5f - ay;
			float u = l2 > 0 ? (fx * dx + fy * dy) / l2 : 0;
			u = u < 0 ? 0 : u > 1 ? 1 : u;
			float ex = fx - u * dx, ey = fy - u * dy;
			unsigned c = cov_of(sqrtf(ex * ex + ey * ey) - th / 2);
			if (c) blend_over(&pix[py * pitch + px], col, c);
		}
	}
}
static void chevron(uint32_t *pix, int pitch, float cx, float cy, float h,
		    int dir, uint32_t col) {
	float hx = h * 0.28f * dir, hy = h / 2;
	line_aa(pix, pitch, cx - hx, cy - hy, cx + hx, cy, 3.f, col);
	line_aa(pix, pitch, cx + hx, cy, cx - hx, cy + hy, 3.f, col);
}
#define CHEV_W 12

static int glyph_idx(unsigned char c) { return c >= 32 && c <= 126 ? c - 32 : '?' - 32; }

#define SYM_CROSS    "\x01"
#define SYM_CIRCLE   "\x02"
#define SYM_TRIANGLE "\x03"
#define SYM_SQUARE   "\x04"
static int is_sym(unsigned char c) { return c >= 1 && c <= 4; }
static int cap_h(int px);
static float sym_size(int px) { return cap_h(px) * 1.15f; }
static int sym_adv(int px) { return (int)(sym_size(px) + px * 0.30f + 0.5f); }
static void draw_sym(uint32_t *pix, int pitch, float cx, float cy, float d,
		     unsigned char c, uint32_t fg) {
	static const uint32_t k_col[5] = { 0,
		0x00ffa87a,
		0x006b6bff,
		0x00a8d35f,
		0x00d38af2 };
	uint32_t col = k_col[c] | (fg & 0xff000000u);
	float u = d * 0.82f, th = d * 0.14f < 2.f ? 2.f : d * 0.14f;
	switch (c) {
	case 1: {
		float e = u * 0.96f / 2;
		line_aa(pix, pitch, cx - e, cy - e, cx + e, cy + e, th, col);
		line_aa(pix, pitch, cx - e, cy + e, cx + e, cy - e, th, col);
		break; }
	case 2: {
		float o = u * 1.02f + th;
		ring_rr(pix, pitch, cx - o / 2, cy - o / 2, o, o, o / 2, th, col);
		break; }
	case 3: {
		float sd = u * 1.12f, h = sd * 0.866f, gy = cy - h / 12;
		line_aa(pix, pitch, cx, gy - h / 2, cx - sd / 2, gy + h / 2, th, col);
		line_aa(pix, pitch, cx - sd / 2, gy + h / 2, cx + sd / 2, gy + h / 2, th, col);
		line_aa(pix, pitch, cx + sd / 2, gy + h / 2, cx, gy - h / 2, th, col);
		break; }
	case 4: {
		float a = u * 0.92f + th;
		ring_rr(pix, pitch, cx - a / 2, cy - a / 2, a, a, th * 1.1f, th, col);
		break; }
	default: break;
	}
}

static int kern_of(const wmf_font *f, int l, int r) {
	int pair = l * 95 + r, lo = 0, hi = f->nkern - 1;
	while (lo <= hi) {
		int m = (lo + hi) / 2;
		if (f->kern[m].pair == pair) return f->kern[m].delta;
		if (f->kern[m].pair < pair) lo = m + 1; else hi = m - 1;
	}
	return 0;
}
static int text_w(int px, const char *s) {
	const wmf_font *f = wmf_get(px);
	int w = 0, prev = -1;
	for (; *s; s++) {
		if (is_sym((unsigned char)*s)) { w += sym_adv(px); prev = -1; continue; }
		int gi = glyph_idx((unsigned char)*s);
		if (prev >= 0 && f->nkern) w += kern_of(f, prev, gi);
		w += f->glyphs[gi].advance;
		prev = gi;
	}
	return w;
}
static int cap_h(int px) { return wmf_get(px)->glyphs['H' - 32].h; }

static void draw_text(uint32_t *pix, int pitch, int x, int base, int px,
		      const char *s, uint32_t fg) {
	const wmf_font *f = wmf_get(px);
	int pen = x, prev = -1;
	for (; *s; s++) {
		if (is_sym((unsigned char)*s)) {
			int a = sym_adv(px);
			draw_sym(pix, pitch, pen + a / 2.f, base - cap_h(px) / 2.f,
				 sym_size(px), (unsigned char)*s, fg);
			pen += a;
			prev = -1;
			continue;
		}
		int gi = glyph_idx((unsigned char)*s);
		const wmf_glyph *g = &f->glyphs[gi];
		if (prev >= 0 && f->nkern) pen += kern_of(f, prev, gi);
		int gx = pen + g->xoff, gy = base - g->yoff;
		for (int r = 0; r < g->h; r++) {
			int dy = gy + r;
			if (dy < 0 || dy >= s_ch) continue;
			const uint8_t *row = f->bitmap + g->ofs + r * g->w;
			for (int c = 0; c < g->w; c++) {
				int dx = gx + c;
				if (dx < 0 || dx >= s_cw || !row[c]) continue;
				blend_over(&pix[dy * pitch + dx], fg, row[c]);
			}
		}
		pen += g->advance;
		prev = gi;
	}
}
static void text_at(uint32_t *pix, int pitch, int x, float cy, int px,
		    const char *s, uint32_t fg) {
	draw_text(pix, pitch, x, (int)(cy + cap_h(px) / 2.f + 0.5f), px, s, fg);
}
static void text_right(uint32_t *pix, int pitch, int xr, float cy, int px,
		       const char *s, uint32_t fg) {
	text_at(pix, pitch, xr - text_w(px, s), cy, px, s, fg);
}
static void text_center(uint32_t *pix, int pitch, float cx, float cy, int px,
			const char *s, uint32_t fg) {
	text_at(pix, pitch, (int)(cx - text_w(px, s) / 2.f + 0.5f), cy, px, s, fg);
}
static void pad_wrap2(const char *s, int px, int maxw, char *l1, char *l2, size_t n);
static void text_fit(char *out, size_t on, int px, const char *s, int maxw) {
	snprintf(out, on, "%s", s);
	if (text_w(px, out) <= maxw) return;
	size_t n = strlen(out);
	while (n > 1) {
		out[--n] = 0;
		char t[192];
		snprintf(t, sizeof t, "%s...", out);
		if (text_w(px, t) <= maxw) { snprintf(out, on, "%s", t); return; }
	}
}

typedef enum {
	M_ACT,
	M_INT,
	M_ENUM,
	M_INFO,
} mtype;

enum mact {
	A_NONE,
	A_RESUME,
	A_SAVE,
	A_LOAD,
	A_RESET,
	A_SHOT,
	A_SWAP,
	A_GAMES,
	A_CREDITS,
	A_EXIT,
};

typedef struct mitem {
	const char *label;
	mtype type;
	int  *ival;
	int   imin, imax;
	int   cur;
	const char **names;
	int   action;
	int   persist;
	void (*on_change)(int cur);
	const char *sval;
	const char *help;
	int   live;
} mitem;

static int s_open = 0;
static void menu_finish_close(void);
static u16 touch_press(void);
static int s_mscreen_set, s_open_src, s_screen;
static const char *s_mscreen_names[] = { "Auto", "TV", "GamePad", "Both" };
static const char *s_launch_names[] = { "Game list", "Last game" };
static int s_launch_set = -1;
static volatile int s_home_req;
static int s_launch_list;
extern int wiiu_launch_unattended(void);
extern int wiiu_pad_menu_src(void);
static int screen_resolve(int set, int src) {
	if (set == 1) return 1;
	if (set == 2) return 2;
	if (set == 3) return 0;
	return src == 1 ? 2 : src == 2 ? 1 : 0;
}
int wiiu_menu_screen(void) { return s_screen; }
static int s_cursor = 0;
static unsigned s_seq = 0;
static int s_slot = 0;
static u16 s_prev_btn = 0xffff;

#define V_PICK    1
#define V_CREDITS 2
static int s_view = 0;
static int s_cscroll = 0;
static int credits_max(void);
static int credits_rows(int pad);
static int picker_rows(void);
static void menu_cache_free(void);
static int s_gcur = 0, s_gtop = 0;

#define NITEMS 40
static mitem s_items[NITEMS];
static int s_nitems;

#define NPAGES 4
static const char *s_page_names[NPAGES] = { "Game", "Video", "Controls", "System" };
static int s_pfirst[NPAGES + 1];
static int s_page = 0;

static int page_rows_max(void) {
	int m = 1;
	for (int p = 0; p < NPAGES; p++)
		if (s_pfirst[p + 1] - s_pfirst[p] > m)
			m = s_pfirst[p + 1] - s_pfirst[p];
	return m;
}
static void page_set(int p) {
	s_page = (p % NPAGES + NPAGES) % NPAGES;
	s_cursor = s_pfirst[s_page];
}

static const char *s_cpu_names[]   = { "jit", "linterp", "interp" };
static const char *s_rnd_names[]   = { "CPU", "GPU" };
static const char *s_onoff_names[] = { "off", "on" };

#define SEAT_CH (WIIU_PAD_MAXDEV + 2)
static const char   *s_seat_names[2][SEAT_CH];
static unsigned char s_seat_codes[2][SEAT_CH];
static int           s_seat_n[2];
static unsigned char s_seat_ask[2];
static int           s_seat_item[2];
static char          s_ctrl_conn[128];

static int seat_index(int p, unsigned char code) {
	for (int k = 0; k < s_seat_n[p]; k++) if (s_seat_codes[p][k] == code) return k;
	return 0;
}
static void seat_add(int p, unsigned char code) {
	if (s_seat_n[p] >= SEAT_CH) return;
	for (int k = 0; k < s_seat_n[p]; k++) if (s_seat_codes[p][k] == code) return;
	s_seat_codes[p][s_seat_n[p]] = code;
	s_seat_names[p][s_seat_n[p]++] = wiiu_pad_seat_name(code);
}
static void seats_scan(void) {
	wiiu_pad_dev d[WIIU_PAD_MAXDEV];
	int n = wiiu_pad_devices(d, WIIU_PAD_MAXDEV);
	if (n < 0) n = 0;
	for (int p = 0; p < 2; p++) {
		s_seat_n[p] = 0;
		s_seat_ask[p] = wiiu_pad_seat(p + 1);
		seat_add(p, p == 0 ? WPS_AUTO : WPS_NONE);
		for (int k = 0; k < n; k++) seat_add(p, d[k].code);
		seat_add(p, s_seat_ask[p]);
	}
	int o = 0;
	s_ctrl_conn[0] = 0;
	for (int k = 0; k < n && o < (int)sizeof s_ctrl_conn - 40; k++)
		o += snprintf(s_ctrl_conn + o, sizeof s_ctrl_conn - o, "%s%s%s", k ? ", " : "",
			      wiiu_pad_seat_name(d[k].code),
			      d[k].player == 1 ? " (P1)" : d[k].player == 2 ? " (P2)" : "");
	if (!n) snprintf(s_ctrl_conn, sizeof s_ctrl_conn, "none");
}
static void ch_seat1(int cur);
static void ch_seat2(int cur);
static void seat_change(int p, int cur) {
	if (cur < 0 || cur >= s_seat_n[p]) return;
	unsigned char c = s_seat_codes[p][cur];
	int q = !p;
	s_seat_ask[p] = c;
	if (c != WPS_AUTO && c != WPS_NONE && s_seat_ask[q] == c) {
		s_seat_ask[q] = q == 0 ? WPS_AUTO : WPS_NONE;
		wiiu_pad_seat_request(q + 1, s_seat_ask[q]);
		s_items[s_seat_item[q]].cur = seat_index(q, s_seat_ask[q]);
	}
	wiiu_pad_seat_request(p + 1, c);
}
static void ch_seat1(int cur) { seat_change(0, cur); }
static void ch_seat2(int cur) { seat_change(1, cur); }

static const char *s_lay_names[WPL_MAX_LAYOUTS];
static const char *const s_preset_disp[WPL_PRESETS] = {
	"PS style", "Wii U style" };
static const char *const s_preset_help[WPL_PRESETS] = {
	"Buttons in the same places as on a PlayStation pad.",
	"A is the main button, like in Wii U games: A gives " SYM_CROSS ", B gives " SYM_CIRCLE "." };
static char s_lay_help[2][128];
static int s_lay_item[2], s_lay_n;
static void lay_help(int p) {
	int sel = wiiu_padlay_sel(p + 1);
	snprintf(s_lay_help[p], sizeof s_lay_help[p], "%s",
		 sel >= 0 && sel < WPL_PRESETS ? s_preset_help[sel] : "A button layout file from the SD card (" WS_SD_DIR "/pads).");
	s_items[s_lay_item[p]].help = s_lay_help[p];
}
static void lay_names(void) {
	s_lay_n = wiiu_padlay_count();
	if (s_lay_n < 1) s_lay_n = 1;
	if (s_lay_n > WPL_MAX_LAYOUTS) s_lay_n = WPL_MAX_LAYOUTS;
	for (int k = 0; k < s_lay_n; k++)
		s_lay_names[k] = k < WPL_PRESETS ? s_preset_disp[k] : wiiu_padlay_name(k);
	for (int p = 0; p < 2; p++) {
		mitem *it = &s_items[s_lay_item[p]];
		it->imax = s_lay_n - 1;
		it->cur = wiiu_padlay_sel(p + 1);
		if (it->cur < 0 || it->cur >= s_lay_n) it->cur = 0;
		lay_help(p);
	}
}
static void lay_change(int p, int cur) {
	wiiu_padlay_choose(p + 1, cur);
	lay_help(p);
}
static void ch_lay1(int cur) { lay_change(0, cur); }
static void ch_lay2(int cur) { lay_change(1, cur); }
static const char *s_scale_names[] = { "Native", "2x", "4x" };

#define FLAG_DIR WS_SD_ROOT "/"

extern void wiiu_sdscan_request(void);

static int flag_exists(const char *name) {
	char p[160];
	snprintf(p, sizeof(p), FLAG_DIR "%s", name);
	FILE *f = fopen(p, "r");
	if (f) { fclose(f); return 1; }
	return 0;
}

static void flag_touch(const char *name, int on) {
	char p[160];
	snprintf(p, sizeof(p), FLAG_DIR "%s", name);
	if (on) { FILE *f = fopen(p, "w"); if (f) fclose(f); }
	else remove(p);
	wiiu_sdscan_request();
}

static int flag_read_int(const char *name, int dflt) {
	char p[160];
	snprintf(p, sizeof(p), FLAG_DIR "%s", name);
	FILE *f = fopen(p, "r");
	if (!f) return dflt;
	int v = dflt;
	if (fscanf(f, "%d", &v) != 1) v = dflt;
	fclose(f);
	return v;
}

static void flag_write_int(const char *name, int v) {
	if (v <= 0) { flag_touch(name, 0); return; }
	char p[160];
	snprintf(p, sizeof(p), FLAG_DIR "%s", name);
	FILE *f = fopen(p, "w");
	if (f) { fprintf(f, "%d\n", v); fclose(f); }
	wiiu_sdscan_request();
}

static void ch_launch(int cur) {
	s_launch_set = cur;
	flag_write_int("launchmode", cur);
}

static void ch_mscreen(int cur) {
	s_mscreen_set = cur;
	flag_write_int("menuscreen", cur);
	s_screen = screen_resolve(cur, s_open_src);
}
extern int  wiiu_gx2gpu_fellback(void);
extern int  wiiu_gx2_on(void);
extern int  wiiu_gx2_live_enabled(void);
extern void wiiu_gx2_live_set(int on);
extern void wiiu_gx2_live_renderer(int on);
extern void wiiu_gx2_live_scale(int v);
extern void wiiu_gx2_live_notex(int on);
extern void wiiu_gx2_live_noreplay(int on); extern void wiiu_gx2gpu_drfast(int on);
extern int wiiu_running_cpu_mode(void);
static int s_cpu_item = -1;
static int s_cpu_pending = 0;

static int cpu_live_capable(int mode) {
	return wiiu_running_cpu_mode() != 2 && mode != 2;
}

static void menu_apply_cpu(int mode) {
	FILE *f = fopen(WS_SD_ROOT "/cpumode.txt", "w");
	if (f) { fprintf(f, "%s\n", s_cpu_names[mode]); fclose(f); }
	wiiu_sdscan_request();
	if (cpu_live_capable(mode)) {
		wiiu_lightrec_set_interp(mode == 1);
		s_cpu_pending = 0;
	} else {
		s_cpu_pending = (mode != wiiu_running_cpu_mode());
	}
}

static void ch_renderer(int cur) {
	flag_touch("gx2swrender", cur == 0);
	flag_touch("gx2", cur == 1);
	if (wiiu_gx2_live_enabled()) {
		wiiu_gx2_live_renderer(cur == 1);
	} else {
	}
}
extern void wiiu_gx2gpu_menu_scale(int v);
extern int wiiu_gx2gpu_user_scale(void);
static void ch_scale(int cur) {
	int v = cur == 2 ? 4 : cur + 1;
	flag_write_int("gx2hires", v);
	wiiu_gx2gpu_menu_scale(v);
}
extern void wiiu_gx2gpu_set_intpres(int on);
extern int wiiu_gx2gpu_get_intpres(void);
static void ch_intpres(int cur) {
	flag_touch("gx2intpres", cur);
	wiiu_gx2gpu_set_intpres(cur);
}
static void ch_crt(int cur) {
	flag_touch("gx2crt", cur);
}
static void ch_notex(int cur) {
	flag_touch("gx2_notex", cur);
	if (wiiu_gx2_live_enabled()) wiiu_gx2_live_notex(cur);
}
static void ch_noreplay(int cur) {
	flag_touch("gx2_noreplay", cur);
	if (wiiu_gx2_live_enabled()) wiiu_gx2_live_noreplay(cur);
}
static void ch_drfast(int cur) {
	flag_touch("gx2drfast", cur);
	wiiu_gx2gpu_drfast(cur);
}
static void ch_live(int cur) {
	flag_touch("gx2_nolive", !cur);
	wiiu_gx2_live_set(cur);
}
static void ch_slot(int v)      { savestates_select_slot((unsigned)v); }

static int s_fps_on = -1;
int wiiu_fps_enabled(void) {
	if (s_fps_on < 0) s_fps_on = flag_exists("fps");
	return s_fps_on;
}
static void ch_fps(int cur) {
	flag_touch("fps", cur);
	s_fps_on = cur;
}

static void ch_framecap(int cur) {
	flag_touch("nocap", !cur);
	{ extern void wiiu_framecap_set(int); wiiu_framecap_set(cur); }
}

#define MAX_BIOS 8
static char s_bios_names[MAX_BIOS][24];
static const char *s_bios_ptrs[MAX_BIOS];
static int s_bios_n = 0;
static int s_bios_sel = 0;

static const char *s_bios_cands[] = {
	"default", "SCPH1001.BIN", "SCPH1002.BIN", "SCPH1003.BIN",
	"SCPH101.BIN", "SCPH7001.BIN", "SCPH5501.BIN", NULL
};

static void menu_scan_bios(void) {
	s_bios_n = 0;
	for (int i = 0; s_bios_cands[i] && s_bios_n < MAX_BIOS; i++) {
		const char *n = s_bios_cands[i];
		if (i > 0) {
			char p[160];
			snprintf(p, sizeof(p),
				 WS_SD_ROOT "/bios/%s", n);
			FILE *f = fopen(p, "r");
			if (!f) continue;
			fclose(f);
		}
		strncpy(s_bios_names[s_bios_n], n, sizeof(s_bios_names[0]) - 1);
		s_bios_names[s_bios_n][sizeof(s_bios_names[0]) - 1] = 0;
		s_bios_ptrs[s_bios_n] = s_bios_names[s_bios_n];
		s_bios_n++;
	}
	if (s_bios_sel >= s_bios_n) s_bios_sel = 0;
}

static void menu_apply_bios(int idx) {
	s_bios_sel = idx;
	FILE *f = fopen(WS_SD_ROOT "/bios_sel.txt", "w");
	if (f) {
		fprintf(f, "%s\n", s_bios_names[idx]);
		fclose(f);
	}
	wiiu_sdscan_request();
}

static void ch_bios(int cur) { menu_apply_bios(cur); }

extern const char *wiiu_build_id(void);
extern const char *wiiu_version(void);

static void menu_build(void) {
	wiiu_sdscan_request();
	menu_scan_bios();
	int sc = wiiu_gx2gpu_user_scale();
	if (sc != 1 && sc != 2 && sc != 4) sc = 1;
	int i = 0;
	s_view = 0;
	static char s_info_ver[32];
	snprintf(s_info_ver, sizeof(s_info_ver), "%s", wiiu_version());

	s_pfirst[0] = i;
	s_items[i++] = (mitem){ .label="Resume", .help="Close this menu and go back to the game.",         .type=M_ACT,  .action=A_RESUME };
	s_items[i++] = (mitem){ .label="Game select", .help="Pick another game from your games folder and start it right away.",    .type=M_ACT,  .action=A_GAMES };
	s_items[i++] = (mitem){ .label="Save state", .help="Save the game exactly as it is into the selected state slot.",     .type=M_ACT,  .action=A_SAVE };
	s_items[i++] = (mitem){ .label="Load state", .help="Restore the game from the selected state slot.",     .type=M_ACT,  .action=A_LOAD };
	s_items[i++] = (mitem){ .label="State slot", .help="Which of the 10 slots Save state and Load state use.",     .type=M_INT,
			      .ival=&s_slot, .imin=0, .imax=9, .on_change=ch_slot };
	s_items[i++] = (mitem){ .label="Swap disc", .help="Insert the next disc of a multi-disc game.",      .type=M_ACT,  .action=A_SWAP };
	s_items[i++] = (mitem){ .label="Reset console", .help="Restart the game from the beginning, like pressing the console reset button.",  .type=M_ACT,  .action=A_RESET };
	s_items[i++] = (mitem){ .label="Exit to Wii U menu", .help="Quit PolyLatte and return to the Wii U menu.", .type=M_ACT, .action=A_EXIT };

	s_pfirst[1] = i;
	s_items[i++] = (mitem){ .label="Renderer", .help="CPU draws exactly like the PlayStation; GPU draws at four times its resolution.", .live=2, .type=M_ENUM,
			      .imin=0, .imax=1, .names=s_rnd_names,
			      .cur=wiiu_gx2_on() && !wiiu_gx2gpu_fellback(), .persist=1,
			      .on_change=ch_renderer };
	s_items[i++] = (mitem){ .label="Integer scaling", .help="Sharp pixels at whole-number sizes; adds black borders.",  .type=M_ENUM,
			      .imin=0, .imax=1, .names=s_onoff_names,
			      .cur=wiiu_gx2gpu_get_intpres(), .persist=0,
			      .on_change=ch_intpres };
	s_items[i++] = (mitem){ .label="Show FPS", .help="Shows the frame rate in a corner of the screen.", .live=1,   .type=M_ENUM,
			      .imin=0, .imax=1, .names=s_onoff_names,
			      .cur=flag_exists("fps"), .persist=1,
			      .on_change=ch_fps };
	{ extern int wiiu_framecap(void);
	  s_items[i++] = (mitem){ .label="Frame limit", .help="Keeps the game at its normal speed; turn off to run as fast as possible.", .live=1,   .type=M_ENUM,
			      .imin=0, .imax=1, .names=s_onoff_names,
			      .cur=wiiu_framecap(), .persist=1,
			      .on_change=ch_framecap }; }

	s_pfirst[2] = i;
	seats_scan();
	s_seat_item[0] = i;
	s_items[i++] = (mitem){ .label="Player 1", .help="Auto lets every controller play player 1. Pick one to keep the others free for player 2.", .type=M_ENUM,
			      .imin=0, .imax=s_seat_n[0] - 1, .names=s_seat_names[0],
			      .cur=seat_index(0, s_seat_ask[0]), .on_change=ch_seat1 };
	s_seat_item[1] = i;
	s_items[i++] = (mitem){ .label="Player 2", .help="The controller for the second player. None leaves the second port empty.", .type=M_ENUM,
			      .imin=0, .imax=s_seat_n[1] - 1, .names=s_seat_names[1],
			      .cur=seat_index(1, s_seat_ask[1]), .on_change=ch_seat2 };
	s_items[i++] = (mitem){ .label="Connected", .help="Controllers the Wii U sees now, and the player each one plays.", .type=M_INFO, .sval=s_ctrl_conn };
	wiiu_padlay_open();
	s_lay_item[0] = i;
	s_items[i++] = (mitem){ .label="Player 1 buttons", .type=M_ENUM,
			      .imin=0, .imax=0, .names=s_lay_names, .on_change=ch_lay1 };
	s_lay_item[1] = i;
	s_items[i++] = (mitem){ .label="Player 2 buttons", .type=M_ENUM,
			      .imin=0, .imax=0, .names=s_lay_names, .on_change=ch_lay2 };
	lay_names();

	s_pfirst[3] = i;
	s_cpu_item = -1;
	s_items[i++] = (mitem){ .label="BIOS", .help="Which PlayStation BIOS file to boot with; default uses the built-in one.",           .type=M_ENUM,
			      .imin=0, .imax=s_bios_n - 1, .names=s_bios_ptrs,
			      .cur=s_bios_sel, .persist=1, .on_change=ch_bios };
	{ static int s_ms_read;
	  if (!s_ms_read) { s_ms_read = 1; s_mscreen_set = flag_read_int("menuscreen", 0); }
	  if (s_mscreen_set < 0 || s_mscreen_set > 3) s_mscreen_set = 0; }
	s_items[i++] = (mitem){ .label="Menu screen", .help="Auto: the menu opens on the GamePad, or on the TV if another controller opened it.", .type=M_ENUM,
			      .imin=0, .imax=3, .names=s_mscreen_names,
			      .cur=s_mscreen_set, .persist=1, .on_change=ch_mscreen };
	if (s_launch_set < 0 || s_launch_set > 1) s_launch_set = flag_read_int("launchmode", 0) == 1;
	s_items[i++] = (mitem){ .label="At launch", .help="Game list: start on the list of your games. Last game: start the game you played last.", .type=M_ENUM,
			      .imin=0, .imax=1, .names=s_launch_names,
			      .cur=s_launch_set, .persist=1, .on_change=ch_launch };
	s_items[i++] = (mitem){ .label="Version", .help="The build of PolyLatte you are running.",        .type=M_INFO, .sval=s_info_ver };
	s_items[i++] = (mitem){ .label="Credits", .help="The people and projects PolyLatte is built on.", .type=M_ACT, .action=A_CREDITS };
	s_items[i++] = (mitem){ .label="Game",           .type=M_INFO, .help="The disc serial number of the running game.", .sval=CdromId };

	s_pfirst[NPAGES] = i;
	s_nitems = i;
	page_set(s_page);
}

int wiiu_menu_active(void) { return s_open; }
unsigned wiiu_menu_seq(void) { return s_seq; }

static void games_count_line(char *line, size_t n) {
	int shown = wiiu_games_count(), total = wiiu_games_total();
	if (total > shown) snprintf(line, n, "%d of %d games", shown, total);
	else snprintf(line, n, "%d games", shown);
}

static void picker_open(void) {
	wiiu_games_scan();
	s_gcur = wiiu_games_current();
	if (s_gcur < 0 || s_gcur >= wiiu_games_count()) s_gcur = 0;
	{ int pr = picker_rows();
	  s_gtop = s_gcur >= pr ? s_gcur - pr / 2 : 0;
	  if (s_gtop > wiiu_games_count() - pr) s_gtop = wiiu_games_count() - pr;
	  if (s_gtop < 0) s_gtop = 0; }
	s_view = V_PICK;
}
static void credits_open(void) { s_cscroll = 0; s_view = V_CREDITS; }

static void menu_activate(void) {
	switch (s_items[s_cursor].action) {
	case A_RESUME: s_open = 0; break;
	case A_SAVE:   wiiu_state_request = 1; break;
	case A_LOAD:   wiiu_state_request = 2; break;
	case A_RESET:  wiiu_state_request = 3; s_open = 0; break;
	case A_SHOT:   wiiu_shot_request = 1; break;
	case A_SWAP:   wiiu_menu_swap_next(); break;
	case A_GAMES:  picker_open(); break;
	case A_CREDITS: credits_open(); break;
	case A_EXIT:   menu_finish_close(); wiiu_pad_settings_flush(); wiiu_exit_menu_req = 1; s_open = 0; break;
	default: break;
	}
}

static int s_was_open;
static void menu_finish_close(void) {
	s_was_open = 0;
	s_launch_list = 0;
	wiiu_padlay_close();
	menu_cache_free();
}

#define TOUR_STEP_MS 6000
enum { TOUR_OFF, TOUR_WAIT, TOUR_RUN, TOUR_DONE };
static int s_tour = TOUR_OFF;
static int s_tour_step;
static u64 s_tour_t0, s_tour_delay_ms, s_tour_next;
static void menu_tour_tick(void) {
	u64 now = OSTicksToMilliseconds(OSGetSystemTime());
	if (s_tour == TOUR_WAIT) {
		if (now - s_tour_t0 < s_tour_delay_ms) return;
		s_page = 0;
		if (!s_open && s_was_open) menu_finish_close();
		s_open_src = 0;
		menu_build(); s_open = 1; s_seq++;
		s_screen = screen_resolve(s_mscreen_set, 0);
		s_tour = TOUR_RUN; s_tour_step = 0; s_tour_next = now + TOUR_STEP_MS;
		return;
	}
	if (!s_open) {
		s_tour = TOUR_DONE;
		return;
	}
	if (now < s_tour_next) return;
	s_tour_next = now + TOUR_STEP_MS;
	switch (++s_tour_step) {
	case 1: picker_open(); break;
	case 2: s_view = 0; page_set(1); break;
	case 3: page_set(2); break;
	case 4: page_set(3); break;
	case 5: credits_open(); break;
	case 6: s_cscroll = credits_max(); break;
	default: s_open = 0; s_tour = TOUR_DONE; break;
	}
	s_seq++;
}

static void menu_open_now(int src) {
	if (s_was_open) menu_finish_close();
	s_open_src = src;
	menu_build(); s_open = 1; s_seq++;
	s_screen = screen_resolve(s_mscreen_set, src);
}

void wiiu_menu_home_request(void) { s_home_req = 1; }

void wiiu_menu_frame_hook(void) {
	static int s_launch_checked;
	if (!s_launch_checked) {
		s_launch_checked = 1;
		{ extern char *wiiu_iso_name(void);
		}
		if (!s_open && flag_read_int("launchmode", 0) != 1 && !wiiu_launch_unattended()) {
			s_page = 0;
			menu_open_now(0);
			picker_open();
			s_launch_list = 1;
		}
	}
	if (s_home_req && !s_open) {
		s_home_req = 0;
		menu_open_now(0);
	}
}

u16 wiiu_menu_pad(u16 btn) {
	static int s_auto_open;
	extern int wiiu_sd_has(const char *);
	int mo = wiiu_sd_has("menuopen");
	if (!s_auto_open && mo) {
		s_auto_open = 1;
		char w[16] = "";
		FILE *f = fopen(FLAG_DIR "menuopen", "r");
		if (f) { if (fscanf(f, "%15s", w) != 1) w[0] = 0; fclose(f); }
		if (!strncmp(w, "tour", 4) && (w[4] == 0 || w[4] == ':')) {
			s_tour_delay_ms = w[4] == ':' ? (u64)atoi(w + 5) * 1000 : 40000;
			s_tour_t0 = OSTicksToMilliseconds(OSGetSystemTime());
			s_tour = TOUR_WAIT;
		} else {
			s_page = 0;
			if (!s_open && s_was_open) menu_finish_close();
			s_open_src = 0;
			menu_build(); s_open = 1; s_seq++;
			s_screen = screen_resolve(s_mscreen_set, 0);
			if (!strcmp(w, "games")) picker_open();
			if (!strcmp(w, "credits")) credits_open();
		}
	} else if (s_auto_open && !mo) {
		s_auto_open = 0;
		s_tour = TOUR_OFF;
	}
	if (s_tour != TOUR_OFF && s_tour != TOUR_DONE) menu_tour_tick();

	static wiiu_menu_combo s_combo = { 1, 0 };
	{ static int s_hw = -1;
	  if (s_hw < 0) {
		s_hw = OSGetCodegenCore() != 0;
		if (s_hw) { s_combo.rearm_ms = 150; s_combo.cooldown_ms = 400; }
	  } }
	static int s_post_close;
	if (s_post_close) {
		if (btn == 0xffff) s_post_close = 0;
		else { s_prev_btn = btn; return 0xffff; }
	}
	if (s_home_req) {
		s_home_req = 0;
		if (s_open) {
			s_open = 0;
			s_post_close = 1;
		} else {
			menu_open_now(0);
		}
		s_seq++;
		s_prev_btn = btn;
		return 0xffff;
	}
	int combo_now = (btn & MENU_OPEN_MASK) == 0;
	u64 combo_now_ms = OSTicksToMilliseconds(OSGetSystemTime());

	if (wiiu_menu_combo_tick(&s_combo, btn, MENU_OPEN_MASK, combo_now_ms)) {
		if (!s_open) {
			if (s_was_open) menu_finish_close();
			s_open_src = wiiu_pad_menu_src();
			menu_build(); s_open = 1;
			s_screen = screen_resolve(s_mscreen_set, s_open_src);
		}
		else s_open = 0;
		s_seq++;
		if (s_open)
			((void)0);
		else ((void)0);
		if (!s_open) s_post_close = 1;
		s_prev_btn = btn;
		return 0xffff;
	}

	if (!s_open && s_was_open) {
		menu_finish_close();
		s_post_close = 1;
		s_prev_btn = btn; return 0xffff;
	}
	s_was_open = s_open;
	if (!s_open) { s_prev_btn = btn; return btn; }

	if (combo_now) { s_prev_btn = btn; return 0xffff; }

	u16 press = (u16)(~btn) & s_prev_btn;
	press |= touch_press();
	if (press) s_seq++;

	if (s_view) {
		static u16 s_rep_dirs;
		static u64 s_rep_next;
		u64 now = OSTicksToMilliseconds(OSGetSystemTime());
		u16 dirs = (u16)(~btn) & (BTN_UP|BTN_DOWN|BTN_LEFT|BTN_RIGHT);
		if (dirs != s_rep_dirs) { s_rep_dirs = dirs; s_rep_next = now + 350; }
		u16 rep = 0;
		if (s_rep_dirs && now >= s_rep_next) {
			rep = s_rep_dirs;
			s_rep_next = now + 110;
		}
		u16 mv = (u16)(press | rep);
		if (s_view == V_CREDITS) {
			int cm = credits_max(), pg = credits_rows(s_screen == 2) - 1;
			if (mv & BTN_UP)    s_cscroll--;
			if (mv & BTN_DOWN)  s_cscroll++;
			if (mv & BTN_LEFT)  s_cscroll -= pg;
			if (mv & BTN_RIGHT) s_cscroll += pg;
			if (s_cscroll > cm) s_cscroll = cm;
			if (s_cscroll < 0) s_cscroll = 0;
			if (mv) s_seq++;
			if (press & BTN_CROSS) { s_view = 0; s_seq++; }
			s_prev_btn = btn;
			return 0xffff;
		}
		int n = wiiu_games_count();
		if (n <= 0) {
			s_gcur = s_gtop = 0;
		} else {
			if (mv & BTN_UP)    { if (--s_gcur < 0) s_gcur = n - 1; }
			if (mv & BTN_DOWN)  { if (++s_gcur >= n) s_gcur = 0; }
			int pr = picker_rows();
			if (mv & BTN_LEFT)  { s_gcur -= pr; if (s_gcur < 0) s_gcur = 0; }
			if (mv & BTN_RIGHT) { s_gcur += pr; if (s_gcur >= n) s_gcur = n - 1; }
			if (s_gcur < s_gtop) s_gtop = s_gcur;
			if (s_gcur >= s_gtop + pr) s_gtop = s_gcur - pr + 1;
		}
		if (mv) s_seq++;
		if (press & BTN_CIRCLE) {
			if (s_launch_list && s_gcur == wiiu_games_current()) {
				s_view = 0;
				s_open = 0;
			} else if (n > 0 && wiiu_menu_game_boot(s_gcur)) {
				s_view = 0;
				s_open = 0;
			}
			s_seq++;
		}
		if (press & BTN_CROSS) { s_view = 0; s_seq++; }
		s_prev_btn = btn;
		return 0xffff;
	}

	if (press & BTN_L1) page_set(s_page - 1);
	if (press & BTN_R1) page_set(s_page + 1);
	if (press & BTN_UP)    { if (--s_cursor < s_pfirst[s_page]) s_cursor = s_pfirst[s_page + 1] - 1; }
	if (press & BTN_DOWN)  { if (++s_cursor >= s_pfirst[s_page + 1]) s_cursor = s_pfirst[s_page]; }
	if (press & BTN_CIRCLE) menu_activate();
	if (press & BTN_CROSS) s_open = 0;

	mitem *it = &s_items[s_cursor];
	if (press)
		((void)0);
	if (it->type == M_INT && it->ival) {
		int changed = 0;
		if (press & BTN_LEFT)  { (*it->ival)--;
			if (*it->ival < it->imin) *it->ival = it->imax;
			changed = 1; }
		if (press & BTN_RIGHT) { (*it->ival)++;
			if (*it->ival > it->imax) *it->ival = it->imin;
			changed = 1; }
		if (changed && it->on_change) it->on_change(*it->ival);
	}
	if (it->type == M_ENUM && it->names) {
		int changed = 0;
		if (press & BTN_LEFT)  { it->cur--;
			if (it->cur < it->imin) it->cur = it->imax;
			changed = 1; }
		if (press & BTN_RIGHT) { it->cur++;
			if (it->cur > it->imax) it->cur = it->imin;
			changed = 1; }
		if (changed && it->on_change) it->on_change(it->cur);
	}

	s_prev_btn = btn;
	return 0xffff;
}

static SDL_Texture *s_menu_tex = NULL;
static SDL_Renderer *s_menu_rend = NULL;
static int s_menu_tw = 0, s_menu_th = 0;
static unsigned s_tex_seq;
static int s_tex_valid = 0;
static uint32_t *s_cache = NULL;
static int s_cache_tw, s_cache_th;
static unsigned s_cache_seq;
static void menu_cache_free(void) {
	free(s_cache); s_cache = NULL; s_cache_tw = s_cache_th = 0;
}

#define RGBA(r,g,b,a) ((uint32_t)(((a) << 24) | ((b) << 16) | ((g) << 8) | (r)))
#define COL_PANEL   RGBA(16, 22, 30, 235)
#define COL_BORDER  RGBA(255, 255, 255, 20)
#define COL_ACCENT  RGBA(0x4f, 0xb3, 0xff, 255)
#define COL_SELFILL RGBA(0x4f, 0xb3, 0xff, 36)
#define COL_TEXT    RGBA(0xee, 0xf3, 0xf8, 255)
#define COL_MUTED   RGBA(0x93, 0xa4, 0xb8, 255)
#define COL_DIM     RGBA(0x7f, 0x90, 0xa4, 255)
#define COL_KEYBG   RGBA(0x2a, 0x34, 0x42, 255)
#define COL_KEYTX   RGBA(0xc9, 0xd4, 0xe0, 255)
#define COL_TOGOFF  RGBA(0x3a, 0x46, 0x56, 255)
#define COL_KNOBOFF RGBA(0xc9, 0xd4, 0xe0, 255)
#define COL_WHITE   RGBA(255, 255, 255, 255)
#define COL_HELPBG  RGBA(255, 255, 255, 10)
#define COL_HELPTX  RGBA(0xb6, 0xc3, 0xd2, 255)
#define COL_ICON    RGBA(0x2f, 0x6f, 0xd6, 255)
#define COL_ONACC   RGBA(0x08, 0x13, 0x1f, 255)
#define COL_SEGSEL  RGBA(0xe9, 0xf1, 0xf8, 255)
#define COL_CHIP    RGBA(255, 255, 255, 15)

#define PW       1350
#define PAD      48
#define HDR_Y    36
#define HDR_H    72
#define TAB_Y    132
#define TAB_H    54
#define DIV_Y    198
#define ROWS_Y   210
#define ROW_H    60
#define PROW_H   60
#define GAP      18
#define HELP_H   72
#define FOOT_H   48
#define BOT      30
#define LIST_Y   (TAB_Y + 12)

static void menu_box(int *tw, int *th) {
	*tw = PW;
	*th = ROWS_Y + ROW_H * page_rows_max() + GAP + HELP_H + GAP + FOOT_H + BOT;
}
static int foot_y(void) {
	int tw, th;
	menu_box(&tw, &th);
	return th - BOT - FOOT_H;
}
static int picker_rows(void) { return (foot_y() - GAP - LIST_Y) / PROW_H; }

#define PCX0       166
#define PCX1       562
#define PROW_Y0    82
#define PROW_H34   34
#define PHELP_Y    (PROW_Y0 + 9 * PROW_H34 + 12)
#define CL_PITCH_TV  34
#define CL_PITCH_PAD 22
typedef struct { char t[112]; unsigned char k; } cline;
typedef struct { int n, built; cline l[160]; } clay;
static clay s_clay[2];
static const struct { const char *head, *who, *lic; } k_credits[] = {
	{ "PolyLatte - Wii U port", "Etsitpab", NULL },
	{ "Based on WiiStation (WiiSXRX_2022)", "xjsxjs197, saulfabreg (Wii VC Project), Jokippo, DDinghoya and contributors", NULL },
	{ "WiiSX-RX", "NiuuS", NULL },
	{ "WiiSX / CubeSX", "emu_kidid, tehpola, sepp256, matguitarist, Daxtsu, Mystro256, FIX94", NULL },
	{ "PCSX, PCSX-Reloaded, PCSX-ReARMed", "the PCSX teams", NULL },
	{ "P.E.Op.S. Soft GPU, DFXVideo, DFSound", "Pete Bernert and the P.E.Op.S. team", NULL },
	{ "Lightrec", "Paul Cercueil", "LGPL-2.1+" },
	{ "GNU lightning", "Paulo Cesar Pereira de Andrade and contributors", "LGPL-3.0+" },
	{ "libchdr", "Romain Tisserand; zlib, LZMA SDK, Zstandard", "BSD-3-Clause" },
	{ "SDL 2", "Sam Lantinga and contributors", "zlib" },
	{ "SDL 2 Wii U port", "GaryOderNichts, Ash Logan, Roberto Van Eeden, Daniel K. O.", "zlib" },
	{ "wut, devkitPPC", "devkitPro and contributors", NULL },
	{ "Quicksand font", "The Quicksand Project Authors", "SIL OFL 1.1" },
	{ "DejaVu Sans", "Bitstream, Tavmjong Bah, DejaVu fonts team", NULL },
};
static const char *k_credits_notes[] = {
	"Full list and licences: CREDITS.md in the source repository.",
	"PlayStation is a trademark of Sony Interactive Entertainment, Wii U of Nintendo. Not affiliated.",
};
static void cl_push(clay *c, int k, const char *t) {
	if (c->n >= (int)(sizeof c->l / sizeof c->l[0])) return;
	c->l[c->n].k = (unsigned char)k;
	snprintf(c->l[c->n].t, sizeof c->l[c->n].t, "%s", t);
	c->n++;
}
static void cl_wrap(clay *c, int k, int px, int maxw, const char *s) {
	char cur[112] = "";
	while (*s) {
		while (*s == ' ') s++;
		const char *e = s;
		while (*e && *e != ' ') e++;
		char t[112];
		snprintf(t, sizeof t, cur[0] ? "%s %.*s" : "%s%.*s", cur, (int)(e - s), s);
		if (cur[0] && text_w(px, t) > maxw) {
			cl_push(c, k, cur);
			snprintf(cur, sizeof cur, "%.*s", (int)(e - s), s);
		} else snprintf(cur, sizeof cur, "%s", t);
		s = e;
	}
	if (cur[0]) cl_push(c, k, cur);
}
static const clay *cl_get(int pad) {
	clay *c = &s_clay[pad];
	if (c->built) return c;
	int px = pad ? 16 : 24, maxw = pad ? PCX1 - PCX0 - 28 : PW - 2 * PAD - 60;
	for (unsigned i = 0; i < sizeof k_credits / sizeof *k_credits; i++) {
		if (i) cl_push(c, 0, "");
		cl_push(c, 1, k_credits[i].head);
		cl_wrap(c, 2, px, maxw, k_credits[i].who);
		if (k_credits[i].lic) cl_wrap(c, 3, px, maxw, k_credits[i].lic);
	}
	for (unsigned i = 0; i < sizeof k_credits_notes / sizeof *k_credits_notes; i++) {
		cl_push(c, 0, "");
		cl_wrap(c, 3, px, maxw, k_credits_notes[i]);
	}
	c->built = 1;
	return c;
}
static int credits_rows(int pad) {
	return pad ? (PHELP_Y + 40 - PROW_Y0) / CL_PITCH_PAD
		   : (foot_y() - GAP - LIST_Y) / CL_PITCH_TV;
}
static int credits_max(void) {
	int m = 0;
	for (int pad = 0; pad < 2; pad++) {
		if (s_screen == (pad ? 1 : 2)) continue;
		int v = cl_get(pad)->n - credits_rows(pad);
		if (v > m) m = v;
	}
	return m;
}

static void serial_fmt(char *out, size_t n) {
	int ok = strlen(CdromId) == 9;
	for (int i = 0; ok && i < 9; i++)
		ok = i < 4 ? (CdromId[i] >= 'A' && CdromId[i] <= 'Z')
			   : (CdromId[i] >= '0' && CdromId[i] <= '9');
	if (ok) snprintf(out, n, "%.4s-%s", CdromId, CdromId + 4);
	else snprintf(out, n, "%s", CdromId);
}
static int game_title(char *out, size_t n) {
	int cnt = wiiu_games_count(), cur = wiiu_games_current();
	if (cnt > 0 && cur >= 0 && cur < cnt) {
		const char *nm = wiiu_games_name(cur);
		const char *sl = strchr(nm, '/');
		const char *t = sl ? sl + 1 : nm;
		if (*t) { snprintf(out, n, "%s", t); return 1; }
	}
	serial_fmt(out, n);
	if (!out[0]) snprintf(out, n, "PlayStation");
	return 0;
}
static void initials(char *out, const char *title, int is_title) {
	int k = 0, start = 1;
	if (is_title)
		for (const char *p = title; *p && k < 2; p++) {
			int al = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
				 (*p >= '0' && *p <= '9');
			if (al && start) {
				out[k++] = (*p >= 'a' && *p <= 'z') ? *p - 32 : *p;
				start = 0;
			} else if (!al) start = 1;
		}
	if (!k) { out[0] = 'P'; out[1] = 'S'; k = 2; }
	out[k] = 0;
}

static const char *apply_note(const mitem *it) {
	if (it->type != M_ENUM && it->type != M_INT) return "";
	if (it->on_change == ch_seat1 || it->on_change == ch_seat2 ||
	    it->on_change == ch_lay1 || it->on_change == ch_lay2)
		return "Applies when the menu closes";
	if (!it->persist) return "Applies now";
	if (s_cpu_item >= 0 && it == &s_items[s_cpu_item])
		return cpu_live_capable(it->cur) && !s_cpu_pending ?
			"Applies now" : "Saved for next launch";
	if (it->live == 1 || (it->live == 2 && wiiu_gx2_live_enabled()))
		return "Applies now";
	return "Saved for next launch";
}

static float keycap_w(const char *s) {
	float w = text_w(16, s) + 26;
	return w < 42 ? 42 : w;
}
static void keycap(uint32_t *pix, int pitch, float x, float cy, const char *s,
		   float *wout) {
	float w = keycap_w(s);
	fill_rr(pix, pitch, x, cy - 18, w, 36, 12, COL_KEYBG);
	text_center(pix, pitch, x + w / 2, cy, 16, s, COL_KEYTX);
	if (wout) *wout = w;
}
static void round_key(uint32_t *pix, int pitch, float x, float cy, const char *s) {
	fill_circle(pix, pitch, x + 21, cy, 42, COL_KEYBG);
	text_center(pix, pitch, x + 21, cy, 16, s, COL_KEYTX);
}
typedef struct { uint32_t txt, muted, btn; } mapcol;
static const char *const k_ctl_short[16] = { "A", "B", "X", "Y", "L", "R", "ZL", "ZR",
	"L3", "R3", "Up", "Down", "Left", "Right", "+", "-" };
#define MAP_W(h) ((h) * 3.15f)
static const int k_dia_ctl[4] = { 2, 0, 1, 3 };
static const float k_dia_x[4] = { 0, 1, 0, -1 }, k_dia_y[4] = { -1, 0, 1, 0 };
static void map_picture(uint32_t *pix, int pitch, float x, float y, float h, int pl,
			const mapcol *col) {
	float u = h / 100.f, R = 26 * u, W = 30 * u, D = 29 * u, cy = y + 42 * u;
	int fpx = h >= 160 ? 24 : 16, lpx = h >= 160 ? 32 : 24;
	float lx = x + W + D / 2, rx = lx + 2 * W + D + 28 * u;
	for (int k = 0; k < 4; k++) {
		int t = wiiu_padlay_bind(pl, k_dia_ctl[k]);
		float bx = lx + k_dia_x[k] * W, by = cy + k_dia_y[k] * R;
		fill_circle(pix, pitch, bx, by, D, col->btn);
		text_center(pix, pitch, bx, by, lpx, k_ctl_short[k_dia_ctl[k]], col->txt);
		bx = rx + k_dia_x[k] * W;
		fill_circle(pix, pitch, bx, by, D, col->btn);
		if (t >= 13 && t <= 16)
			draw_sym(pix, pitch, bx, by, D * 0.5f,
				 (unsigned char)(t == 13 ? 3 : t == 14 ? 2 : t == 15 ? 1 : 4), col->txt);
		else
		{ char lab[16]; text_fit(lab, sizeof lab, 16, t ? wiiu_psx_label(t) : "-", (int)D);
			text_center(pix, pitch, bx, by, 16, lab, col->txt); }
	}
	chevron(pix, pitch, (lx + rx) / 2, cy, 16 * u, 1, col->muted);
	text_center(pix, pitch, lx, y + h - 5 * u, 16, "Wii U", col->muted);
	text_center(pix, pitch, rx, y + h - 5 * u, 16, "gives", col->muted);
	{
		static const int c[6] = { 4, 5, 6, 7, 15, 14 };
		static const char *const nm[6] = { "L", "R", "ZL", "ZR", "-", "+" };
		float sx = rx + W + D / 2 + 26 * u, rowh = (h - 4 * u) / 6;
		for (int k = 0; k < 6; k++) {
			float ry = y + rowh * (k + 0.5f);
			int t = wiiu_padlay_bind(pl, c[k]);
			text_right(pix, pitch, (int)(sx + 14 * u), ry, fpx, nm[k], col->muted);
			chevron(pix, pitch, sx + 22 * u, ry, 8 * u < 9 ? 9 : 8 * u, 1, col->muted);
			char lab[24];
			text_fit(lab, sizeof lab, fpx, t ? wiiu_psx_label(t) : "-", (int)(x + MAP_W(h) - (sx + 30 * u)));
			text_at(pix, pitch, (int)(sx + 30 * u), ry, fpx, lab, col->txt);
		}
	}
}

static void toggle_h(uint32_t *pix, int pitch, float xr, float cy, int on, float h) {
	float w = h * 78.f / 45.f, x = xr - w, y = cy - h / 2;
	fill_rr(pix, pitch, x, y, w, h, h / 2, on ? COL_ACCENT : COL_TOGOFF);
	fill_circle(pix, pitch, on ? x + w - h / 2 : x + h / 2, cy, h * 0.8f,
		    on ? COL_WHITE : COL_KNOBOFF);
}
static void toggle(uint32_t *pix, int pitch, float xr, float cy, int on) {
	toggle_h(pix, pitch, xr, cy, on, 45);
}
static float segmented_w(int px, const char *a, const char *b) {
	float pad = px * 40.f / 24.f;
	return text_w(px, a) + text_w(px, b) + 2 * pad + 6;
}
static void segmented_sz(uint32_t *pix, int pitch, float xr, float cy,
			 const char *a, const char *b, int sel, int dim, int px, float h) {
	float pad = px * 40.f / 24.f;
	float wa = text_w(px, a) + pad, wb = text_w(px, b) + pad;
	float x = xr - (wa + wb) - 6;
	fill_rr(pix, pitch, x, cy - h / 2, wa + wb + 6, h, h / 2, COL_TOGOFF);
	float sx = sel ? x + 3 + wa : x + 3;
	fill_rr(pix, pitch, sx, cy - h / 2 + 3, sel ? wb : wa, h - 6, (h - 6) / 2,
		dim ? COL_DIM : COL_SEGSEL);
	text_center(pix, pitch, x + 3 + wa / 2, cy, px, a, sel ? COL_MUTED : COL_ONACC);
	text_center(pix, pitch, x + 3 + wa + wb / 2, cy, px, b, sel ? COL_ONACC : COL_MUTED);
}
static void segmented(uint32_t *pix, int pitch, float xr, float cy,
		      const char *a, const char *b, int sel, int dim) {
	segmented_sz(pix, pitch, xr, cy, a, b, sel, dim, 24, 48);
}
static void stepper(uint32_t *pix, int pitch, float xr, float cy,
		    const char *v, uint32_t col) {
	chevron(pix, pitch, xr - CHEV_W / 2.f, cy, 24, 1, COL_ACCENT);
	int tr = (int)xr - CHEV_W - 18;
	text_right(pix, pitch, tr, cy, 24, v, col);
	chevron(pix, pitch, tr - text_w(24, v) - 18 - CHEV_W / 2.f, cy, 24, -1,
		COL_ACCENT);
}

void wiiu_menu_render(uint32_t *pix, int pitch, int ox, int oy) {
	int tw, th;
	menu_box(&tw, &th);
	char line[96], title[96], ini[4], serial[24];
	float X = (float)ox, Y = (float)oy;
	const int rx = ox + PW - PAD;
	const int cwid = PW - 2 * PAD;

	fill_rr(pix, pitch, X, Y, tw, th, 33, COL_PANEL);
	ring_rr(pix, pitch, X, Y, tw, th, 33, 1, COL_BORDER);

	int is_title = 0;
	if (s_view) snprintf(title, sizeof title, s_view == V_CREDITS ? "Credits" : "Choose a game");
	else is_title = game_title(title, sizeof title);
	initials(ini, title, is_title);
	float hy = Y + HDR_Y, hcy = hy + HDR_H / 2;
	fill_rr(pix, pitch, X + PAD, hy, HDR_H, HDR_H, 18, COL_ICON);
	text_center(pix, pitch, X + PAD + HDR_H / 2.f, hcy, 32, ini, COL_WHITE);
	snprintf(line, sizeof line, "v%s", wiiu_version());
	float chw = text_w(16, line) + 36;
	fill_rr(pix, pitch, rx - chw, hcy - 18, chw, 36, 18, COL_CHIP);
	text_center(pix, pitch, rx - chw / 2, hcy, 16, line, COL_DIM);
	int tx0 = ox + PAD + HDR_H + 24;
	int maxt = (int)(rx - chw - 24) - tx0;
	if (s_view) {
		text_fit(line, sizeof line, 32, title, maxt);
		text_at(pix, pitch, tx0, hcy - 17, 32, line, COL_TEXT);
		games_count_line(line, sizeof line);
		if (s_view == V_CREDITS) snprintf(line, sizeof line, "PolyLatte");
		text_at(pix, pitch, tx0, hcy + 21, 24, line, COL_MUTED);
	} else {
		text_fit(line, sizeof line, 32, title, maxt);
		text_at(pix, pitch, tx0, hcy - 17, 32, line, COL_TEXT);
		serial_fmt(serial, sizeof serial);
		snprintf(line, sizeof line, "%s", is_title && serial[0] ? serial : "PlayStation");
		int sx = tx0;
		text_at(pix, pitch, sx, hcy + 21, 24, line, COL_MUTED);
		if (wiiu_menu_disc_count() > 1) {
			sx += text_w(24, line) + 18;
			fill_circle(pix, pitch, sx, hcy + 21, 5, COL_MUTED);
			snprintf(line, sizeof line, "Disc %d of %d",
				 wiiu_menu_disc_index() + 1, wiiu_menu_disc_count());
			text_at(pix, pitch, sx + 18, hcy + 21, 24, line, COL_MUTED);
		}
	}

	const int fy = oy + foot_y();
	if (!s_view) {
		float tcy = Y + TAB_Y + TAB_H / 2.f;
		keycap(pix, pitch, X + PAD, tcy, "L", NULL);
		keycap(pix, pitch, rx - keycap_w("R"), tcy, "R", NULL);
		float tot = 0;
		for (int p = 0; p < NPAGES; p++)
			tot += text_w(24, s_page_names[p]) + 48 + (p ? 12 : 0);
		float px = X + PW / 2.f - tot / 2;
		for (int p = 0; p < NPAGES; p++) {
			float w = text_w(24, s_page_names[p]) + 48;
			if (p == s_page) fill_rr(pix, pitch, px, tcy - 24, w, 48, 24, COL_ACCENT);
			text_center(pix, pitch, px + w / 2, tcy, 24, s_page_names[p],
				    p == s_page ? COL_ONACC : COL_MUTED);
			px += w + 12;
		}
		fill_rr(pix, pitch, X + PAD, Y + DIV_Y, cwid, 1, 0, COL_BORDER);

		for (int i = s_pfirst[s_page]; i < s_pfirst[s_page + 1]; i++) {
			mitem *it = &s_items[i];
			float ry = Y + ROWS_Y + (i - s_pfirst[s_page]) * ROW_H;
			float cy = ry + ROW_H / 2.f;
			if (i == s_cursor) {
				fill_rr(pix, pitch, X + PAD, ry + 3, cwid, ROW_H - 6, 18, COL_SELFILL);
				ring_rr(pix, pitch, X + PAD, ry + 3, cwid, ROW_H - 6, 18, 3, COL_ACCENT);
			}
			text_at(pix, pitch, ox + PAD + 30, cy, 24, it->label, COL_TEXT);
			float vr = (float)(rx - 30);
			if (it->type == M_INT && it->ival) {
				snprintf(line, sizeof line, "%d", *it->ival);
				stepper(pix, pitch, vr, cy, line, COL_TEXT);
			} else if (it->type == M_INFO && it->sval) {
				text_right(pix, pitch, (int)vr, cy, 24, it->sval, COL_MUTED);
			} else if (it->type == M_ENUM && it->names) {
				int dim = (i == s_cpu_item && s_cpu_pending);
				if (it->names == s_onoff_names)
					toggle(pix, pitch, vr, cy, it->cur);
				else if (it->imax - it->imin == 1)
					segmented(pix, pitch, vr, cy, it->names[0],
						  it->names[1], it->cur, dim);
				else
					stepper(pix, pitch, vr, cy, it->names[it->cur],
						dim ? COL_DIM : COL_TEXT);
			} else if (it->type == M_ACT) {
				chevron(pix, pitch, vr - CHEV_W / 2.f, cy, 24, 1, COL_DIM);
			}
		}

		for (int p = 0; p < 2; p++) {
			if (s_cursor != s_lay_item[p]) continue;
			int nrows = s_pfirst[s_page + 1] - s_pfirst[s_page];
			float top = Y + ROWS_Y + nrows * ROW_H + 16;
			float hmax = Y + ROWS_Y + ROW_H * page_rows_max() - top;
			float h = hmax > 200 ? 200 : hmax;
			static const mapcol tc = { COL_TEXT, COL_MUTED, COL_KEYBG };
			if (h >= 100)
				map_picture(pix, pitch, X + PW / 2.f - MAP_W(h) / 2, top, h, p + 1, &tc);
		}

		float hby = Y + ROWS_Y + ROW_H * page_rows_max() + GAP;
		fill_rr(pix, pitch, X + PAD, hby, cwid, HELP_H, 21, COL_HELPBG);
		fill_rr(pix, pitch, X + PAD + 18, hby + 16, 6, HELP_H - 32, 3, COL_ACCENT);
		char l2[96];
		pad_wrap2(s_items[s_cursor].help ? s_items[s_cursor].help : "", 24,
			  cwid - 36 - 24 - 24, line, l2, sizeof line);
		float hlc = hby + HELP_H / 2.f;
		if (l2[0]) {
			text_at(pix, pitch, ox + PAD + 18 + 6 + 18, hlc - 14, 24, line, COL_HELPTX);
			text_at(pix, pitch, ox + PAD + 18 + 6 + 18, hlc + 14, 24, l2, COL_HELPTX);
		} else
			text_at(pix, pitch, ox + PAD + 18 + 6 + 18, hlc, 24, line, COL_HELPTX);
	} else if (s_view == V_CREDITS) {
		fill_rr(pix, pitch, X + PAD, Y + TAB_Y, cwid, 1, 0, COL_BORDER);
		const clay *c = cl_get(0);
		int rows = credits_rows(0), top = s_cscroll;
		if (top > c->n - rows) top = c->n - rows;
		if (top < 0) top = 0;
		static const uint32_t kc[4] = { 0, COL_ACCENT, COL_TEXT, COL_MUTED };
		for (int r = 0; r < rows && top + r < c->n; r++) {
			const cline *l = &c->l[top + r];
			if (l->k) text_at(pix, pitch, ox + PAD + 30, Y + LIST_Y + r * CL_PITCH_TV + CL_PITCH_TV / 2.f,
					  24, l->t, kc[l->k]);
		}
		if (c->n > rows) {
			float ah = (float)(rows * CL_PITCH_TV), bh = ah * rows / c->n;
			if (bh < 36) bh = 36;
			float by = Y + LIST_Y + (ah - bh) * top / (c->n - rows);
			fill_rr(pix, pitch, X + PW - 30, Y + LIST_Y, 6, ah, 3, COL_BORDER);
			fill_rr(pix, pitch, X + PW - 30, by, 6, bh, 3, COL_ACCENT);
		}
	} else {
		fill_rr(pix, pitch, X + PAD, Y + TAB_Y, cwid, 1, 0, COL_BORDER);
		int n = wiiu_games_count(), cur = wiiu_games_current();
		int prows = picker_rows();
		if (!n)
			text_at(pix, pitch, ox + PAD + 30, Y + LIST_Y + 30, 24,
				"(no games under " WS_SD_DIR "/games/)", COL_MUTED);
		for (int r = 0; r < prows && s_gtop + r < n; r++) {
			int gi = s_gtop + r;
			float ry = Y + LIST_Y + r * PROW_H, cy = ry + PROW_H / 2.f;
			if (gi == s_gcur) {
				fill_rr(pix, pitch, X + PAD, ry + 3, cwid, PROW_H - 6, 18, COL_SELFILL);
				ring_rr(pix, pitch, X + PAD, ry + 3, cwid, PROW_H - 6, 18, 3, COL_ACCENT);
			}
			int run = (gi == cur);
			text_fit(line, sizeof line, 24, wiiu_games_name(gi),
				 cwid - 60 - (run ? 170 : 0));
			text_at(pix, pitch, ox + PAD + 30, cy, 24, line, COL_TEXT);
			if (run)
				text_right(pix, pitch, rx - 30, cy, 24, s_launch_list ? "Last played" : "Running", COL_ACCENT);
		}
		if (n > prows) {
			float ah = (float)(prows * PROW_H);
			float bh = ah * prows / n;
			if (bh < 36) bh = 36;
			float by = Y + LIST_Y + (ah - bh) * s_gtop / (n - prows);
			fill_rr(pix, pitch, X + PW - 30, Y + LIST_Y, 6, ah, 3, COL_BORDER);
			fill_rr(pix, pitch, X + PW - 30, by, 6, bh, 3, COL_ACCENT);
		}
	}

	float fcy = (float)fy + FOOT_H / 2.f;
	float fx = X + PAD;
	if (s_view != V_CREDITS) {
		round_key(pix, pitch, fx, fcy, "A");
		text_at(pix, pitch, (int)fx + 42 + 12, fcy, 24, s_view ? "Boot" : "Select", COL_MUTED);
		fx += 42 + 12 + text_w(24, s_view ? "Boot" : "Select") + 36;
	}
	round_key(pix, pitch, fx, fcy, "B");
	text_at(pix, pitch, (int)fx + 42 + 12, fcy, 24, s_view ? "Back" : "Back to game", COL_MUTED);
	fx += 42 + 12 + text_w(24, s_view ? "Back" : "Back to game") + 36;
	if (s_view == V_CREDITS) {
		text_at(pix, pitch, (int)fx, fcy, 24, "Up / Down to scroll", COL_MUTED);
	} else if (!s_view) {
		float kw;
		keycap(pix, pitch, fx, fcy, "L", &kw);
		fx += kw + 6;
		keycap(pix, pitch, fx, fcy, "R", &kw);
		fx += kw + 12;
		text_at(pix, pitch, (int)fx, fcy, 24, "Pages", COL_MUTED);
		text_right(pix, pitch, rx, fcy, 24, apply_note(&s_items[s_cursor]), COL_DIM);
	} else {
		snprintf(line, sizeof line, "%d of %d",
			 wiiu_games_count() ? s_gcur + 1 : 0, wiiu_games_count());
		text_right(pix, pitch, rx, fcy, 24, line, COL_DIM);
	}
}

static void menu_fit(int tw, int th, int dw, int dh,
		     int *ox, int *oy, int *sw, int *sh) {
	int aw = dw - 16, ah = dh - 16;
	if (aw < 32) aw = dw;
	if (ah < 32) ah = dh;
	int s = 1024;
	if (tw > aw) s = aw * 1024 / tw;
	if (th * s / 1024 > ah) s = ah * 1024 / th;
	if (s > 1024) s = 1024;
	*sw = tw * s / 1024; *sh = th * s / 1024;
	*ox = (dw - *sw) / 2; *oy = (dh - *sh) / 2;
}

void wiiu_menu_draw_frame(uint32_t *pix, int w, int h) {
	if (!s_open) return;
	s_pack = PK_ARGB;
	int tw, th, ox, oy, sw, sh;
	menu_box(&tw, &th);
	menu_fit(tw, th, w, h, &ox, &oy, &sw, &sh);
	if (sw == tw && sh == th) {
		s_cw = w; s_ch = h;
		wiiu_menu_render(pix, w, ox, oy);
		return;
	}
	uint32_t *tmp = malloc((size_t)tw * th * 4);
	if (!tmp) return;
	memset(tmp, 0, (size_t)tw * th * 4);
	s_cw = tw; s_ch = th;
	wiiu_menu_render(tmp, tw, 0, 0);
	for (int y = 0; y < sh; y++) {
		int dy = oy + y;
		if (dy < 0 || dy >= h) continue;
		const uint32_t *sr = tmp + (y * th / sh) * tw;
		for (int x = 0; x < sw; x++) {
			int dx = ox + x;
			if (dx < 0 || dx >= w) continue;
			uint32_t sv = sr[x * tw / sw];
			uint32_t col = ((sv >> 16) & 0xff) | (sv & 0xff00) |
				((sv & 0xff) << 16) | (sv & 0xff000000);
			blend_over(&pix[dy * w + dx], col, 255);
		}
	}
	free(tmp);
}

void wiiu_menu_present(SDL_Renderer *rend, int dw, int dh) {
	if (!s_open || !rend) return;

	int tw, th;
	menu_box(&tw, &th);

	if (!s_menu_tex || s_menu_rend != rend || s_menu_tw != tw || s_menu_th != th) {
		if (s_menu_tex && s_menu_rend == rend) SDL_DestroyTexture(s_menu_tex);
		s_menu_tex = SDL_CreateTexture(rend, SDL_PIXELFORMAT_RGBA8888,
					       SDL_TEXTUREACCESS_STREAMING, tw, th);
		s_menu_rend = rend;
		s_menu_tw = tw; s_menu_th = th;
		s_tex_valid = 0;
		if (!s_menu_tex) return;
		SDL_SetTextureBlendMode(s_menu_tex, SDL_BLENDMODE_NONE);
	}
	if (!s_menu_tex) return;

	if (!s_tex_valid || s_tex_seq != s_seq) {
		uint32_t *pix = malloc((size_t)tw * th * 4);
		if (!pix) { static int pf; if (pf++ < 8) ((void)0); return; }
		memset(pix, 0, (size_t)tw * th * 4);
		s_pack = PK_RGBA;
		s_cw = tw; s_ch = th;
		wiiu_menu_render(pix, tw, 0, 0);

		void *tp; int tpitch;
		if (SDL_LockTexture(s_menu_tex, NULL, &tp, &tpitch) == 0) {
			for (int r = 0; r < th; r++)
				memcpy((uint8_t*)tp + r * tpitch, pix + r * tw, tw * 4);
			SDL_UnlockTexture(s_menu_tex);
			s_tex_valid = 1;
			s_tex_seq = s_seq;
		} else {
			static int lf; if (lf++ < 8) ((void)0);
		}
		free(pix);
	}

	int ox, oy, sw, sh;
	menu_fit(tw, th, dw, dh, &ox, &oy, &sw, &sh);
	SDL_Rect dst = { ox, oy, sw, sh };
	SDL_RenderCopy(rend, s_menu_tex, NULL, &dst);
}

void wiiu_menu_design_size(int *tw, int *th) {
	menu_box(tw, th);
}

void wiiu_menu_render_rgba(uint32_t *pix, int pitch) {
	int tw, th;
	menu_box(&tw, &th);
	memset(pix, 0, (size_t)pitch * th * 4);
	s_pack = PK_RGBA;
	s_cw = tw; s_ch = th;
	wiiu_menu_render(pix, pitch, 0, 0);
}

#define PAD_W      854
#define PAD_H      480
#define PCOL_AMBER RGBA(0x4f, 0xb3, 0xff, 255)
#define PCOL_TEXT  RGBA(0xee, 0xf3, 0xf8, 255)
#define PCOL_MUTED RGBA(0x93, 0xa4, 0xb8, 255)
#define PCOL_DIM   RGBA(0x7f, 0x90, 0xa4, 255)
#define PCOL_DARK  RGBA(0x08, 0x13, 0x1f, 255)
#define PCOL_CARD  RGBA(255, 255, 255, 13)
#define PCOL_SLOT  RGBA(255, 255, 255, 26)
#define PCOL_ON_SEL  RGBA(0x1d, 0x5f, 0x9e, 255)
#define PCOL_OFF_SEL RGBA(0x5a, 0x68, 0x78, 255)
#define PSB_X      10
#define PSB_W      130
#define PPG_Y      66
#define PPG_H      34
#define PCARD_Y    14
#define PCARD_H    56
#define PPANEL_SOLID 576
#define PPANEL_END   854

void wiiu_menu_pad_design_size(int *tw, int *th) { *tw = PAD_W; *th = PAD_H; }

static int s_tp_down, s_tp_edge, s_tp_rel, s_tp_x, s_tp_y;
static int s_tp_x0, s_tp_y0, s_tp_kind, s_tp_drag, s_tp_anchor;
void wiiu_menu_touch(int touched, int x, int y) {
	if (touched && !s_tp_down) { s_tp_edge = 1; s_tp_x0 = x; s_tp_y0 = y; }
	if (!touched && s_tp_down) s_tp_rel = 1;
	if (touched) { s_tp_x = x; s_tp_y = y; }
	s_tp_down = touched;
}
static u16 touch_act(int x, int y);
#define TOUCH_BAR_X1 (PCX1 + 50)
#define TOUCH_DRAG_PX 12
static u16 touch_press(void) {
	u16 ret = 0;
	if (!s_open || s_screen == 1) { s_tp_edge = s_tp_rel = s_tp_kind = 0; return 0; }
	int n = wiiu_games_count();
	int prows = (PHELP_Y + 40 - PROW_Y0) / PROW_H34;
	if (s_tp_edge) {
		s_tp_edge = 0;
		s_tp_drag = 0;
		s_tp_kind = 0;
		int x = s_tp_x0, y = s_tp_y0;
		if (s_view && s_view != V_CREDITS && x > PCX1 + 2 && x <= TOUCH_BAR_X1 && n > 0)
			s_tp_kind = 1;
		else if (s_view && x >= PCX0 - 6 && x <= PCX1 + 6)
			s_tp_kind = 2;
		else
			ret = touch_act(x, y);
		s_tp_anchor = s_view == V_CREDITS ? s_cscroll : s_gcur;
	}
	if (s_tp_kind && s_tp_down) {
		int y = s_tp_y;
		if (s_tp_kind == 1) {
			int ah = prows * PROW_H34, g = (y - PROW_Y0) * (n - 1) / (ah - 1);
			if (y < PROW_Y0) g = 0;
			if (g > n - 1) g = n - 1;
			if (g < 0) g = 0;
			if (g != s_gcur) { s_gcur = g; s_seq++; }
		} else {
			int dy = y - s_tp_y0;
			if (!s_tp_drag && (dy > TOUCH_DRAG_PX || dy < -TOUCH_DRAG_PX)) s_tp_drag = 1;
			if (s_tp_drag && s_view == V_CREDITS) {
				int v = s_tp_anchor - dy / CL_PITCH_PAD, cm = credits_max();
				if (v > cm) v = cm;
				if (v < 0) v = 0;
				if (v != s_cscroll) { s_cscroll = v; s_seq++; }
			} else if (s_tp_drag) {
				int g = s_tp_anchor - dy / PROW_H34;
				if (g > n - 1) g = n - 1;
				if (g < 0) g = 0;
				if (g != s_gcur) { s_gcur = g; s_seq++; }
			}
		}
	}
	if (s_tp_rel) {
		s_tp_rel = 0;
		if (s_tp_kind == 2 && !s_tp_drag) ret = touch_act(s_tp_x0, s_tp_y0);
		s_tp_kind = 0;
	}
	return ret;
}
static u16 touch_act(int x, int y) {
	if (!s_open || s_screen == 1) return 0;
	if (x < PCX0 - 6) {
		int p = (y - PPG_Y) / PPG_H;
		if (y >= PPG_Y && p >= 0 && p < NPAGES) {
			s_view = 0; page_set(p); s_seq++;
		}
		return 0;
	}
	if (x > PCX1 + 6) return 0;
	if (s_view == V_CREDITS)
		return y < (PROW_Y0 + PHELP_Y + 40) / 2 ? BTN_LEFT : BTN_RIGHT;
	if (s_view) {
		int n = wiiu_games_count();
		int prows = (PHELP_Y + 40 - PROW_Y0) / PROW_H34;
		int top = s_gcur - prows / 2;
		if (top > n - prows) top = n - prows;
		if (top < 0) top = 0;
		int r = (y - PROW_Y0) / PROW_H34, gi = top + r;
		if (y < PROW_Y0 || r >= prows || gi >= n) return 0;
		if (gi == s_gcur) return BTN_CIRCLE;
		s_gcur = gi; s_seq++;
		return 0;
	}
	if (y >= PCARD_Y && y < PCARD_Y + PCARD_H) {
		int slots_w = 4 * 24 + 3 * 6;
		int k = (x - (PCX1 - 12 - slots_w)) / 30;
		if (x >= PCX1 - 12 - slots_w && k >= 0 && k < 4) {
			for (int i = 0; i < s_nitems; i++)
				if (s_items[i].ival == &s_slot) {
					s_slot = k;
					if (s_items[i].on_change) s_items[i].on_change(k);
				}
			s_seq++;
		}
		return 0;
	}
	int r = (y - PROW_Y0) / PROW_H34, i = s_pfirst[s_page] + r;
	if (y < PROW_Y0 || i >= s_pfirst[s_page + 1]) return 0;
	if (i != s_cursor) { s_cursor = i; s_seq++; return 0; }
	switch (s_items[i].type) {
	case M_ACT:  return BTN_CIRCLE;
	case M_ENUM: case M_INT: return BTN_RIGHT;
	default:     return 0;
	}
}

static void pad_wrap2(const char *s, int px, int maxw, char *l1, char *l2, size_t n) {
	l1[0] = l2[0] = 0;
	if (text_w(px, s) <= maxw) { snprintf(l1, n, "%s", s); return; }
	size_t best = 0, len = strlen(s);
	for (size_t i = 1; i < len && i < n - 1; i++) {
		if (s[i] != ' ') continue;
		char t[128];
		snprintf(t, sizeof t, "%.*s", (int)i, s);
		if (text_w(px, t) <= maxw) best = i; else break;
	}
	if (!best) { text_fit(l1, n, px, s, maxw); return; }
	snprintf(l1, n, "%.*s", (int)best, s);
	text_fit(l2, n, px, s + best + 1, maxw);
}

static void pad_draw(uint32_t *pix, int pitch) {
	char line[128], l2[128], title[96], ini[4], serial[24];

	for (int x = 0; x < PPANEL_END; x++) {
		float t = x < PPANEL_SOLID ? 0.f : (float)(x - PPANEL_SOLID) / (PPANEL_END - PPANEL_SOLID);
		unsigned a = (unsigned)(242.f * (1.f - t * t * (3.f - 2.f * t)));
		uint32_t v = (16u << 24) | (22u << 16) | (30u << 8) | a;
		for (int y = 0; y < PAD_H; y++) pix[y * pitch + x] = v;
	}

	text_at(pix, pitch, 16, 34, 24, "PolyLatte", PCOL_TEXT);
	for (int p = 0; p < NPAGES; p++) {
		float cy = PPG_Y + p * PPG_H + PPG_H / 2.f;
		if (!s_view && p == s_page)
			fill_rr(pix, pitch, PSB_X, PPG_Y + p * PPG_H + 1, PSB_W, PPG_H - 2, 8, PCOL_AMBER);
		text_at(pix, pitch, PSB_X + 12, cy, 24, s_page_names[p],
			!s_view && p == s_page ? PCOL_DARK : PCOL_MUTED);
	}
	snprintf(line, sizeof line, "v%s", wiiu_version());
	text_at(pix, pitch, 16, PAD_H - 52, 16, line, PCOL_DIM);
	text_at(pix, pitch, 16, PAD_H - 26, 16, s_view == V_CREDITS ? "B back" : s_view ? "A boot  B back" : "L / R pages", PCOL_MUTED);

	const int cw = PCX1 - PCX0;
	fill_rr(pix, pitch, PCX0, PCARD_Y, cw, PCARD_H, 12, PCOL_CARD);
	int is_title = 0;
	if (s_view) snprintf(title, sizeof title, s_view == V_CREDITS ? "Credits" : "Choose a game");
	else is_title = game_title(title, sizeof title);
	initials(ini, title, is_title);
	float icy = PCARD_Y + PCARD_H / 2.f;
	fill_rr(pix, pitch, PCX0 + 8, icy - 20, 40, 40, 10, PCOL_AMBER);
	text_center(pix, pitch, PCX0 + 28, icy, text_w(24, ini) <= 34 ? 24 : 16, ini, PCOL_DARK);
	int tx0 = PCX0 + 8 + 40 + 12;
	int slots_w = 4 * 24 + 3 * 6;
	int maxt = PCX1 - 12 - (s_view ? 0 : slots_w + 12) - tx0;
	text_fit(line, sizeof line, 24, title, maxt);
	text_at(pix, pitch, tx0, PCARD_Y + 19, 24, line, PCOL_TEXT);
	if (s_view) {
		games_count_line(line, sizeof line);
		if (s_view == V_CREDITS) snprintf(line, sizeof line, "PolyLatte");
		text_at(pix, pitch, tx0, PCARD_Y + 41, 16, line, PCOL_MUTED);
	} else {
		serial_fmt(serial, sizeof serial);
		snprintf(line, sizeof line, "%s", is_title && serial[0] ? serial : "PlayStation");
		text_at(pix, pitch, tx0, PCARD_Y + 41, 16, line, PCOL_MUTED);
		if (wiiu_menu_disc_count() > 1) {
			int sx = tx0 + text_w(16, line) + 10;
			fill_circle(pix, pitch, sx, PCARD_Y + 41, 4, PCOL_MUTED);
			snprintf(line, sizeof line, "Disc %d of %d",
				 wiiu_menu_disc_index() + 1, wiiu_menu_disc_count());
			text_at(pix, pitch, sx + 10, PCARD_Y + 41, 16, line, PCOL_MUTED);
		}
		for (int k = 0; k < 4; k++) {
			float sx = PCX1 - 12 - slots_w + k * 30;
			char d[2] = { (char)('0' + k), 0 };
			fill_rr(pix, pitch, sx, icy - 12, 24, 24, 6, k == s_slot ? PCOL_AMBER : PCOL_SLOT);
			text_center(pix, pitch, sx + 12, icy, 16, d, k == s_slot ? PCOL_DARK : PCOL_DIM);
		}
	}

	if (!s_view) {
		for (int i = s_pfirst[s_page]; i < s_pfirst[s_page + 1]; i++) {
			mitem *it = &s_items[i];
			int ry = PROW_Y0 + (i - s_pfirst[s_page]) * PROW_H34;
			float cy = ry + PROW_H34 / 2.f;
			int sel = (i == s_cursor);
			uint32_t tc = sel ? PCOL_DARK : PCOL_TEXT;
			if (sel) fill_rr(pix, pitch, PCX0, ry + 1, cw, PROW_H34 - 2, 8, PCOL_TEXT);

			char val[64] = "";
			uint32_t vc = sel ? PCOL_DARK : PCOL_MUTED;
			int arrows = 0;
			if (it->type == M_INT && it->ival) {
				snprintf(val, sizeof val, "%d", *it->ival);
				vc = tc; arrows = 1;
			} else if (it->type == M_INFO && it->sval) {
				snprintf(val, sizeof val, "%s", it->sval);
			} else if (it->type == M_ENUM && it->names &&
				   (it->names == s_onoff_names ||
				    (it->imax - it->imin == 1 &&
				     text_w(24, it->label) + segmented_w(16, it->names[0], it->names[1]) + 30 <= PCX1 - PCX0))) {
				int lx2 = PCX0 + 14, vr2 = PCX1 - 10;
				text_at(pix, pitch, lx2, cy, 24, it->label, tc);
				if (it->names == s_onoff_names)
					toggle_h(pix, pitch, vr2, cy, it->cur, 24);
				else
					segmented_sz(pix, pitch, vr2, cy, it->names[0], it->names[1], it->cur,
						     i == s_cpu_item && s_cpu_pending, 16, 28);
				continue;
			} else if (it->type == M_ENUM && it->names) {
				snprintf(val, sizeof val, "%s", it->names[it->cur]);
				if (it->names == s_onoff_names) {
					snprintf(val, sizeof val, it->cur ? "On" : "Off");
					vc = it->cur ? (sel ? PCOL_ON_SEL : PCOL_AMBER)
						     : (sel ? PCOL_OFF_SEL : PCOL_DIM);
				} else {
					vc = (i == s_cpu_item && s_cpu_pending) ? (sel ? PCOL_OFF_SEL : PCOL_DIM) : tc;
					arrows = 1;
				}
			}
			arrows = arrows && sel;
			int lx = PCX0 + 14, vr = PCX1 - 14;
			int px = 24, lpx = 24;
			int vw = val[0] ? text_w(24, val) + (arrows ? 2 * (CHEV_W + 8) : 0) : 0;
			if (text_w(24, it->label) + vw + 16 > vr - lx) {
				px = 16;
				vw = val[0] ? text_w(16, val) + (arrows ? 2 * (CHEV_W + 8) : 0) : 0;
				if (text_w(24, it->label) + vw + 16 > vr - lx) lpx = 16;
			}
			text_at(pix, pitch, lx, cy, lpx, it->label, tc);
			if (val[0]) {
				int tr = vr - (arrows ? CHEV_W + 8 : 0);
				char fit[64];
				text_fit(fit, sizeof fit, px, val, vr - lx - text_w(lpx, it->label) - 16 -
					 (arrows ? 2 * (CHEV_W + 8) : 0));
				text_right(pix, pitch, tr, cy, px, fit, vc);
				if (arrows) {
					chevron(pix, pitch, vr - CHEV_W / 2.f, cy, 16, 1, vc);
					chevron(pix, pitch, tr - text_w(px, fit) - 8 - CHEV_W / 2.f, cy, 16, -1, vc);
				}
			}
		}
		for (int p = 0; p < 2; p++) {
			if (s_cursor != s_lay_item[p]) continue;
			int nrows = s_pfirst[s_page + 1] - s_pfirst[s_page];
			float top = PROW_Y0 + nrows * PROW_H34 + 8, h = PHELP_Y - 8 - top;
			if (h > 130) h = 130;
			if (MAP_W(h) > PCX1 - PCX0) h = (PCX1 - PCX0) / MAP_W(1);
			static const mapcol pc = { PCOL_TEXT, PCOL_MUTED, PCOL_SLOT };
			if (h >= 90)
				map_picture(pix, pitch, (PCX0 + PCX1) / 2.f - MAP_W(h) / 2, top, h, p + 1, &pc);
		}
		pad_wrap2(s_items[s_cursor].help ? s_items[s_cursor].help : "", 16,
			  cw - 8, line, l2, sizeof line);
		text_at(pix, pitch, PCX0 + 4, PHELP_Y + 10, 16, line, PCOL_MUTED);
		if (l2[0]) text_at(pix, pitch, PCX0 + 4, PHELP_Y + 30, 16, l2, PCOL_MUTED);
	} else if (s_view == V_CREDITS) {
		const clay *c = cl_get(1);
		int rows = credits_rows(1), top = s_cscroll;
		if (top > c->n - rows) top = c->n - rows;
		if (top < 0) top = 0;
		static const uint32_t kc[4] = { 0, PCOL_AMBER, PCOL_TEXT, PCOL_MUTED };
		for (int r = 0; r < rows && top + r < c->n; r++) {
			const cline *l = &c->l[top + r];
			if (l->k) text_at(pix, pitch, PCX0 + 14, PROW_Y0 + r * CL_PITCH_PAD + CL_PITCH_PAD / 2.f,
					  16, l->t, kc[l->k]);
		}
		if (c->n > rows) {
			float ah = (float)(rows * CL_PITCH_PAD), bh = ah * rows / c->n;
			if (bh < 24) bh = 24;
			float by = PROW_Y0 + (ah - bh) * top / (c->n - rows);
			fill_rr(pix, pitch, PCX1 + 6, PROW_Y0, 8, ah, 4, PCOL_SLOT);
			fill_rr(pix, pitch, PCX1 + 6, by, 8, bh, 4, PCOL_AMBER);
		}
	} else {
		int n = wiiu_games_count(), cur = wiiu_games_current();
		int prows = (PHELP_Y + 40 - PROW_Y0) / PROW_H34;
		int top = s_gcur - prows / 2;
		if (top > n - prows) top = n - prows;
		if (top < 0) top = 0;
		if (!n)
			text_at(pix, pitch, PCX0 + 14, PROW_Y0 + 17, 16,
				"(no games under " WS_SD_DIR "/games/)", PCOL_MUTED);
		for (int r = 0; r < prows && top + r < n; r++) {
			int gi = top + r, ry = PROW_Y0 + r * PROW_H34;
			float cy = ry + PROW_H34 / 2.f;
			int sel = (gi == s_gcur), run = (gi == cur);
			if (sel) fill_rr(pix, pitch, PCX0, ry + 1, cw, PROW_H34 - 2, 8, PCOL_TEXT);
			text_fit(line, sizeof line, 24, wiiu_games_name(gi), cw - 28 - (run ? 100 : 0));
			text_at(pix, pitch, PCX0 + 14, cy, 24, line, sel ? PCOL_DARK : PCOL_TEXT);
			if (run)
				text_right(pix, pitch, PCX1 - 14, cy, 16, s_launch_list ? "Last played" : "Running",
					   sel ? PCOL_ON_SEL : PCOL_AMBER);
		}
		if (n > prows) {
			float ah = (float)(prows * PROW_H34), bh = ah * prows / n;
			if (bh < 24) bh = 24;
			float by = PROW_Y0 + (ah - bh) * top / (n - prows);
			fill_rr(pix, pitch, PCX1 + 6, PROW_Y0, 8, ah, 4, PCOL_SLOT);
			fill_rr(pix, pitch, PCX1 + 6, by, 8, bh, 4, PCOL_AMBER);
		}
	}
}

void wiiu_menu_pad_render_rgba(uint32_t *pix, int pitch) {
	for (int y = 0; y < PAD_H; y++) memset(pix + (size_t)y * pitch, 0, PAD_W * 4);
	s_pack = PK_RGBA;
	s_cw = PAD_W; s_ch = PAD_H;
	pad_draw(pix, pitch);
}

void wiiu_menu_layout(int dw, int dh, int cw, int ch,
		      int *rx, int *ry, int *rw, int *rh) {
	float scf = (float)cw / dw;
	if ((float)ch / dh < scf) scf = (float)ch / dh;
	int vw = (int)(dw * scf), vh = (int)(dh * scf);
	int vx = (cw - vw) / 2, vy = (ch - vh) / 2;
	int tw, th, ox, oy, sw, sh;
	menu_box(&tw, &th);
	menu_fit(tw, th, dw, dh, &ox, &oy, &sw, &sh);
	*rx = vx + ox * vw / dw;
	*ry = vy + oy * vh / dh;
	*rw = sw * vw / dw > 0 ? sw * vw / dw : 1;
	*rh = sh * vh / dh > 0 ? sh * vh / dh : 1;
}

void wiiu_menu_composite_cbuf(GX2ColorBuffer *cb, int dw, int dh) {
	if (!s_open || !cb) return;
	const GX2Surface *sf = &cb->surface;
	if (!sf->image || sf->format != GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8)
		return;
	if (dw <= 0 || dh <= 0) return;

	int tw, th;
	menu_box(&tw, &th);
	if (!s_cache || s_cache_tw != tw || s_cache_th != th || s_cache_seq != s_seq) {
		if (s_cache_tw != tw || s_cache_th != th) menu_cache_free();
		if (!s_cache) s_cache = malloc((size_t)tw * th * 4);
		if (!s_cache) return;
		wiiu_menu_render_rgba(s_cache, tw);
		s_cache_tw = tw; s_cache_th = th; s_cache_seq = s_seq;
	}
	uint32_t *tmp = s_cache;

	int rx, ry, rw, rh;
	wiiu_menu_layout(dw, dh, (int)sf->width, (int)sf->height,
			 &rx, &ry, &rw, &rh);

	uint32_t *buf = (uint32_t *)sf->image;
	int r0 = ry > 0 ? ry : 0, r1 = ry + rh < (int)sf->height ? ry + rh : sf->height;
	int c0 = rx > 0 ? rx : 0, c1 = rx + rw < (int)sf->width ? rx + rw : sf->width;
	for (int y = 0; y < rh; y++) {
		int dy = ry + y;
		if (dy < r0 || dy >= r1) continue;
		const uint32_t *sr = tmp + (y * th / rh) * tw;
		uint32_t *dr = buf + (size_t)dy * sf->pitch;
		for (int x = 0; x < rw; x++) {
			int dx = rx + x;
			if (dx < c0 || dx >= c1) continue;
			uint32_t sv = sr[x * tw / rw];
			uint32_t col = ((sv >> 24) & 0xff) |
				((sv >> 8) & 0xff00) | ((sv << 8) & 0xff0000) |
				((sv << 24) & 0xff000000);
			blend_over(&dr[dx], col, 255);
		}
	}

	if (r1 > r0 && c1 > c0) {
		uintptr_t first = (uintptr_t)sf->image +
			((size_t)r0 * sf->pitch + c0) * 4;
		uintptr_t last = (uintptr_t)sf->image +
			((size_t)(r1 - 1) * sf->pitch + c1) * 4;
		uintptr_t a = first & ~(uintptr_t)31;
		DCFlushRange((void *)a, ((last - a + 31) & ~(uintptr_t)31));
	}
}

void wiiu_fps_render(uint32_t *pix, int pitch, int rows, int fps,
		     int rt, int gfps) {
	char s[24];
	if (rt >= 0 && gfps >= 0)
		snprintf(s, sizeof s, "%d fps %df %d%%", gfps, fps, rt);
	else if (rt >= 0)
		snprintf(s, sizeof s, "%d fps %d%%", fps, rt);
	else
		snprintf(s, sizeof s, "%d fps", fps);
	s_pack = PK_RGBA;
	s_cw = pitch; s_ch = rows;
	draw_text(pix, pitch, 1, 20, 16, s, COL_TEXT);
}
