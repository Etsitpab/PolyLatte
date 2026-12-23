/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "drtight.h"
#include "wiiu_paths.h"
#include "wiiu_attrinv.h"
#include <SDL.h>
extern int gx2_opdone_diag; extern void gx2_opdone_hit(const char *fn);
#define GT_GUARD() do { if (gx2_opdone_diag) gx2_opdone_hit(__func__); } while (0)
#include <SDL_system.h>
#include <malloc.h>
#include <string.h>
#include <setjmp.h>
#include <sys/stat.h>
#include <zlib.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <poll.h>
#include <fcntl.h>
#include <errno.h>

#include <gfd.h>
#include <gx2/clear.h>
#include <gx2/displaylist.h>
#include <gx2/draw.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include <gx2/sampler.h>
#include <gx2/shaders.h>
#include <gx2/state.h>
#include <gx2/context.h>
#include <gx2/surface.h>
#include <gx2/texture.h>
#include <gx2/utils.h>
#include <gx2r/buffer.h>
#include <gx2r/surface.h>
#include <dmae/mem.h>
#include <dmae/sync.h>
#include <coreinit/cache.h>
#include <coreinit/codegen.h>
#include <coreinit/memdefaultheap.h>
#include <coreinit/messagequeue.h>
#include <coreinit/thread.h>
extern void gx2_opdone_draw(int line, int n);
static inline void opd_DrawIndexedEx(GX2PrimitiveMode m, uint32_t c, GX2IndexType it, const void *ix, uint32_t o, uint32_t n, int l)
{ GX2DrawIndexedEx(m, c, it, ix, o, n); if (gx2_opdone_diag) gx2_opdone_draw(l, (int)c); }
static inline void opd_DrawEx(GX2PrimitiveMode m, uint32_t c, uint32_t o, uint32_t n, int l)
{ GX2DrawEx(m, c, o, n); if (gx2_opdone_diag) gx2_opdone_draw(l, (int)c); }
#define GX2DrawIndexedEx(m, c, it, ix, o, n) opd_DrawIndexedEx((m), (c), (it), (ix), (o), (n), __LINE__)
#define GX2DrawEx(m, c, o, n) opd_DrawEx((m), (c), (o), (n), __LINE__)
extern void GX2SampleBottomGPUCycle(uint64_t *result);
extern unsigned long long wiiu_tb_us(unsigned long long dt);
static uint64_t gpub_ts[8][2] __attribute__((aligned(64)));
static unsigned gpub_k;
static unsigned long long gpub_sum, gpub_n, gpub_max;
static void gpu_busy_mark(int end)
{
	GT_GUARD();
	if (end == 0) {
		unsigned r = (gpub_k + 4) & 7;
		DCInvalidateRange(gpub_ts[r], 16);
		if (gpub_ts[r][0] && gpub_ts[r][1] > gpub_ts[r][0]) {
			unsigned long long us = wiiu_tb_us(gpub_ts[r][1] - gpub_ts[r][0]);
			if (us < 1000000) {
				gpub_sum += us; gpub_n++;
				if (us > gpub_max) gpub_max = us;
			}
		}
		gpub_ts[r][0] = gpub_ts[r][1] = 0;
		DCFlushRange(gpub_ts[r], 16);
		if (gpub_n >= 120) {
			SysPrintf("[gpu] busy=%llu max=%llu us/f (n=%llu)\n",
				gpub_sum / gpub_n, gpub_max, gpub_n);
			gpub_sum = gpub_n = gpub_max = 0;
		}
		gpub_k = (gpub_k + 1) & 7;
	}
	GX2SampleBottomGPUCycle(&gpub_ts[gpub_k][end]);
}
static int gx2_dlts = -1;
static uint64_t presg[8] __attribute__((aligned(64)));
static volatile unsigned presg_k;
static uint64_t swp_g[8][2] __attribute__((aligned(64)));
static unsigned swp_k, swp_n;
static unsigned swp_gpu[60], swp_cpu[60], swp_pend[60];
static unsigned setw_wait[60], setw_age[60], setw_n, setw_drain;
static OSTime set_t[2];
static unsigned char set_src[2];
static int u_cmp(const void *a, const void *b)
{ unsigned x = *(const unsigned *)a, y = *(const unsigned *)b; return x < y ? -1 : x > y; }
static OSTime fw_call_t[2];
static int fw_call_poll[2], gx2w_in_poll;
static unsigned fw_lead[60], fw_wait[60], fw_n, fw_npoll;
static int fw_cmp(const void *a, const void *b)
{ unsigned x = *(const unsigned *)a, y = *(const unsigned *)b; return x < y ? -1 : x > y; }
#include <coreinit/time.h>
#include "../../shaders/psx_blit.inc"
#include "../../shaders/psx_op.inc"
#include "../../shaders/psx_opf.inc"
#include "../../shaders/psx_opfn.inc"
#include "../../shaders/psx_op16.inc"
#include "../../shaders/psx_opf16.inc"
#include "../../shaders/psx_opfn16.inc"
#include "../../shaders/psx_opv1b.inc"
#include "../../shaders/psx_opv1b16.inc"
#include "../../shaders/psx_opv1t.inc"
#include "../../shaders/psx_opv1t16.inc"
#include "../../shaders/psx_opv1bt.inc"
#include "../../shaders/psx_opv1bt16.inc"
#include "gx2_v1gate.h"
#include "../../shaders/psx_opv0m.inc"
#include "../../shaders/psx_opv0m16.inc"
#include "gx2_v0gate.h"
#include "../../shaders/psx_opu0.inc"
#include "../../shaders/psx_opu016.inc"
#include "../../shaders/psx_opv0mh.inc"
#include "../../shaders/psx_opv0mh16.inc"
#include "gx2_untexgate.h"
#include "../../shaders/psx_opv1fa.inc"
#include "../../shaders/psx_opv1fa16.inc"
#include "../../shaders/psx_opv1e.inc"
#include "../../shaders/psx_opv1e16.inc"
#include "gx2_v1egate.h"
#include "../../shaders/psx_opv1p.inc"
#include "../../shaders/psx_opv1p16.inc"
#include "../../shaders/psx_opv1sv.inc"
#include "../../shaders/psx_opv1sv16.inc"
#include "../../shaders/psx_opv1sn.inc"
#include "../../shaders/psx_opv1sn16.inc"
#include "../../shaders/psx_opv1fasv.inc"
#include "../../shaders/psx_opv1fasv16.inc"
#include "../../shaders/psx_opv1fasn.inc"
#include "../../shaders/psx_opv1fasn16.inc"
#include "../../shaders/psx_opv1fab.inc"
#include "../../shaders/psx_opv1fab16.inc"
#include "../../shaders/psx_opv1fabsv.inc"
#include "../../shaders/psx_opv1fabsv16.inc"
#include "../../shaders/psx_opv1fabsn.inc"
#include "../../shaders/psx_opv1fabsn16.inc"
#include "../../shaders/psx_opv1fxsv16.inc"
#include "../../shaders/psx_opv1fxsv16k4d.inc"
#include "../../shaders/psx_opv1fxsv16k4n.inc"
#include "../../shaders/psx_opv1fxbsv16.inc"
#include "../../shaders/psx_opv1fxbsv16k4d.inc"
#include "../../shaders/psx_opv1fxbsv16k4n.inc"
#include "gx2_ovlmap.h"
#include "gx2_rts1.h"
extern unsigned long long wiiu_tb_now(void);
static int rtord_ph_on;
#define RTORD_NOW() (rtord_ph_on ? wiiu_tb_now() : 0ull)
#include "gx2_rtord.h"
static void rtord_init(void);
#include "gx2_v1fagate.h"
#include "../../shaders/psx_mkk1.inc"
#include "../../shaders/psx_mkk116.inc"
#include "../../shaders/psx_rgba.inc"
#include "../../SoftGPU/drawGX2.h"
#include "../../SoftGPU/gx2_sync_cov.h"
#include "../../SoftGPU/gx2_fillrow.h"
#include "wiiu_cfg.h"
extern void SysPrintf(const char *fmt, ...);
extern volatile unsigned int wiiu_emu_alive;
extern int wiiu_quit_poll(void);
extern volatile int wiiu_os_quit;
extern volatile int wiiu_exiting;
extern volatile int wiiu_backgrounded;
extern volatile unsigned wiiu_fg_reacq_n;

#define VRAM_W 1024
#define VRAM_H 512

static FILE *gx2_diag_fopen(const char *p, const char *m)
{
	extern int wiiu_hbpoll_disabled(void);
	extern volatile int wiiu_freeze_site;
	if (wiiu_hbpoll_disabled() && m && m[0] == 'r')
		return NULL;
	wiiu_freeze_site = 6;
	FILE *r = (fopen)(p, m);
	wiiu_freeze_site = 0;
	return r;
}
#define fopen(p, m) gx2_diag_fopen(p, m)

static GX2VertexShader *g_vs;
static GX2PixelShader *g_ps;
static GX2FetchShader b_fetch;
static void *b_fetch_prog;
static GX2Texture g_vram[2];
#define GVROT_SLOTS 4
static GX2Texture g_vram_t[2];
static void      *gvrot_base[2];
static uint32_t   gvrot_pitch[2];
static unsigned   gvrot_seq;
static int        gvrot_pending;
static int fb_nswap;
static int gx2_nopoke = -1, gx2_mkfill = -1,
	   gx2_fbquad = 1;
static int gx2_nodfrinv; static unsigned dfr_n_rep, dfr_n_all, dfr_n_mid, dfr_n_drain, dfr_n_ranges;
static unsigned long long dfr_bytes; static volatile int dfr_job_had;
static void sw_flush_attrs(void); static int gx2_mkwrapold;
static int gx2_on_cemu = -1;
static int gx2_mkfill_eff(void)
{
	if (gx2_mkfill < 0) {
		if (gx2_on_cemu < 0)
			gx2_on_cemu = (OSGetCodegenCore() == 0);
		return !gx2_on_cemu;
	}
	return gx2_mkfill;
}
static int zdraw_keep = -1;
static unsigned zdraw_skipped;
static inline int zdraw_ok(int ic)
{
	if (ic > 0 || zdraw_keep > 0) return 1;
	zdraw_skipped++;
	return 0;
}
static int gx2_yswap = -1, gx2_ddraw = -1, gx2_trisplit = -1, gx2_preval = -1, gx2_chunk = -1, gx2_imm = -1, gx2_noprime = -1;
static int gx2_skip[64], gx2_skip_cnt;
static int gx2_noprime_eff(void)
{
	if (gx2_noprime < 0) {
		if (gx2_on_cemu < 0)
			gx2_on_cemu = (OSGetCodegenCore() == 0);
		return !gx2_on_cemu;
	}
	return gx2_noprime;
}
static int gx2_vtag = -1;
static int gx2_nobias = -1;
static int bias_disabled(void)
{
	if (gx2_nobias == -1) {
		FILE *nf = fopen(
			WS_SD_ROOT "/gx2nobias", "r");
		gx2_nobias = nf ? 1 : 0;
		if (nf) fclose(nf);
	}
	return gx2_nobias;
}
static int gx2_vmark = -1;
static int gx2_wbfb;
static volatile unsigned bfb_jobs, bfb_dstb_ops, bfb_serial_fb, bfb_dl_refused;
static int bfb_job_seen;
static int gx2_blendfb = -1;
static int gx2_bfb_mode = 1;
static int rep_bfb; static int gx2_nopoison = -1;
static int gx2_norep = -1;
static int gx2_park = -1;
static int gx2_sel0 = -1;
static int gx2_mirt1 = -1;
static int gx2_k1 = -1, k1_req, k1_drew;
static GX2PixelShader *o_psk1;
static unsigned k1_n, k1_skips; static unsigned long long k1_px;
static int k1_gate(int x0, int y0, int x1, int y1);
static void ovr_flush(void);
static int gx2_rtsync = 0;
static int gx2_rtsync_all = 0;
static int gx2_rtsync_read = 0;
static int rts_need;
static int gx2_rtsync_dstball = 0;
static int gx2_rtsnwsync = 0;
static int gx2_rtsync_chk = 0;
static int rts_track = 0; static unsigned rts_n, rts_skip, rts_n_dstb, rts_n_dstb_skip, rts_n_rd, rts_n_gd;
#define RTS_SITES 8
static int o_vyshift; static int gx2_rtsync_reset = 0;
enum { RTH_INIT, RTH_RESTORED, RTH_RERUN, RTH_IDXT, RTH_NOVOVR, RTH_VEC, RTH_RESET, RTH_N };
static const char *const rts_hook_name[RTH_N] = { "init", "state_restored", "worker_rerun", "idxt_clear", "novovr_memset", "vec_start", "reset_flag" };
static unsigned rts_hook_n[RTH_N]; static unsigned rts_gd_ev, rts_gd_ev_mf; static int rts_gsite;
#define RTS_NEED(v) (rts_need = (v) ? 1 : 0)
#define RTS_CW (VRAM_W / 4)
#define RTS_CH (VRAM_H / 4)
static uint32_t rts_map[RTS_CW * RTS_CH / 32];
static int rts_nwflag;
static unsigned rts_why_nw, rts_why_unk, rts_why_hit, rts_why_gd, rts_why_nwskip;
static int rts_any, rts_gd = 1;
static int rts_smode, rts_wmode, rts_nsr, rts_sr[3][4], rts_wr[4], rts_dhas, rts_dr[4];
typedef struct { int nr, unk, r[3][4]; int w[4]; int hasw, nw, nwfar, part; } rts_op_t;
static int gx2_rts1, gx2_rts1chk;
static rts1_t rtl_rt; static int rts_wop, rts_wpart;
static unsigned rts1_ns, rts1_nh, rts1_nf, rts1_nfw[4], rts1_chkn, rts1_chkdis, rts1_chkviol, rts1_chkskip;
static int bias_on(void); static int gx2_addlay, gx2_awr;
static void al_op(const rts_op_t *ro); static void al_post(void); typedef struct { int dst, blend, tex, bpp, clutP; unsigned mode, mflags, tw, seq, lastseq; int texgrid; } al_ctx_t;
static void bmp_or(uint32_t *bmp, int wpr, int x0, int y0, int x1, int y1);
static int  bmp_any(const uint32_t *bmp, int wpr, int x0, int y0, int x1, int y1);
enum { RWC_DSTB, RWC_OP, RWC_RECT, RWC_MARKER, RWC_NONOP, RWC_N }; enum { RSC_V1SV, RSC_V1SN, RSC_V1PAR, RSC_V1FA, RSC_FASV, RSC_FASN, RSC_OPFN, RSC_OPF, RSC_OTHER, RSC_N };
static int gx2_rtscls, gx2_rtsarm, gx2_rtsdg;
static int rts_opcls, rts_wcls = RWC_NONOP, rts_shc = RSC_OTHER, rts_dvo; static int rts_shc_nx = RSC_OTHER, rts_dvo_nx; static void rts_cls_gd(void);
static void rts_cells(const int *r, int *c)
{
	int x0 = r[0] - 2, y0 = r[1] - 2, x1 = r[2] + 2, y1 = r[3] + 2;
	if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
	if (x1 > VRAM_W) x1 = VRAM_W; if (y1 > VRAM_H) y1 = VRAM_H;
	c[0] = x0 >> 2; c[1] = y0 >> 2;
	c[2] = x1 > x0 ? ((x1 - 1) >> 2) + 1 : c[0];
	c[3] = y1 > y0 ? ((y1 - 1) >> 2) + 1 : c[1];
}
static void rts_arm(const rts_op_t *ro, int dstb)
{
	if (gx2_addlay > 0 && rts_track) al_op(ro);
	if (gx2_rtsdg > 0) { rts_shc = rts_shc_nx; rts_dvo = rts_dvo_nx; }
	rts_need = dstb ? 1 : 0;
	if (!rts_track) return;
	rts_nwflag = ro->nw ? 1 : 0;
	if (ro->nw) {
		rts_wmode = 2; rts_smode = 0; rts_nsr = 0; rts_dhas = 0;
		if (dstb && ro->nwfar && !gx2_rtsnwsync && !gx2_rtsync_dstball) { rts_need = 0; rts_why_nwskip++; }
		return;
	}
	rts_dhas = dstb && ro->hasw;
	if (rts_dhas) for (int k = 0; k < 4; k++) rts_dr[k] = ro->w[k];
	rts_smode = gx2_rtsync_read <= 0 ? 0 : ro->unk ? 2 : (ro->nr ? 1 : 0);
	rts_nsr = gx2_rtsync_read > 0 ? ro->nr : 0;
	for (int i = 0; i < ro->nr; i++)
		for (int k = 0; k < 4; k++) rts_sr[i][k] = ro->r[i][k];
	if (ro->hasw) {
		rts_wmode = 1; rts_wcls = rts_opcls; rts_wop = 1; rts_wpart = ro->part;
		for (int k = 0; k < 4; k++) rts_wr[k] = ro->w[k];
	} else rts_wmode = 0;
}
static void rts_gdirty(void) { rts_gd = 1; if (gx2_rtscls > 0) rts_cls_gd(); }
static void rtgate_reset(void);
static void rts_hook(int id) { rts_hook_n[id]++; rts_gd = 1; if (gx2_rtscls > 0) rts_cls_gd(); }
static void rts_wrect(int site, int x0, int y0, int x1, int y1, const float *xy, int nv)
{
	if (!rts_track) return;
	rts_wmode = 1; rts_wcls = site == 1 ? RWC_MARKER : RWC_NONOP; rts_wop = 0; rts_wpart = 0;
	rts_wr[0] = x0; rts_wr[1] = y0; rts_wr[2] = x1; rts_wr[3] = y1;
}
static void rts_sample_all(void) { if (gx2_rtsync_read > 0) rts_smode = 2; }
static void rts_srect(int x0, int y0, int x1, int y1)
{
	if (gx2_rtsync_read <= 0) return;
	rts_smode = 1; rts_nsr = 1;
	rts_sr[0][0] = x0; rts_sr[0][1] = y0; rts_sr[0][2] = x1; rts_sr[0][3] = y1;
}
static void rts_wnone(void) { if (rts_track) rts_wmode = 2; }
static void rts_wrect_ovr(int site, int oy0, int oy1, const float *xy, int nv)
{
	if (!rts_track) return;
	int a = 1 << 20, b = -1;
	if (oy0 < 512) { int e = oy1 < 512 ? oy1 : 512; a = oy0 - o_vyshift; b = e - o_vyshift; }
	if (oy1 > 512) { int s0 = (oy0 > 512 ? oy0 : 512) - 512, e = oy1 - 512;
		if (s0 < a) a = s0; if (e > b) b = e; }
	rts_wrect(site, 0, a, VRAM_W, b, NULL, 0);
}
static void rts_cls_gd(void) { }
static void rts_cls_after(int r) { (void)r; }
static void rts_cls_post(int synced) { (void)synced; }
static void rts1_chk_skip(void) { }
static void rts1_post(int synced)
{
	if (synced) rts1_clear(&rtl_rt);
	if (rts_wmode == 1 && rts_wr[2] > rts_wr[0] && rts_wr[3] > rts_wr[1]) rts1_push(&rtl_rt, rts_wr, rts_wop, rep_bfb, rts_wpart, 1);
}
static int rts_decide0(void)
{
	if (gx2_rtsync_all) { rts_n++; return 1; }
	int mhit = 0, hit = 0, dsk = 0;
	if (rts_need) {
		if (gx2_rtsync_dstball || !rts_dhas) {
			hit = 1;
			if (!gx2_rtsync_dstball) { if (rts_nwflag) rts_why_nw++; else rts_why_unk++; }
		} else {
			if (gx2_rts1 > 0 && !rtl_rt.why && gx2_yswap <= 0) {
				mhit = rts1_hit(&rtl_rt, rts_dr, bias_on() ? 1 : 0);
				hit = mhit || rts_gd;
				if (hit) rts1_nh++; else { rts1_ns++; if (gx2_rts1chk > 0) rts1_chk_skip(); }
			} else {
				int c[4]; rts_cells(rts_dr, c);
				mhit = rts_any && bmp_any(rts_map, RTS_CW / 32, c[0], c[1], c[2], c[3]);
				hit = mhit || rts_gd;
				if (gx2_rts1 > 0) { rts1_nf++; rts1_nfw[rtl_rt.why ? rtl_rt.why : RTS1_NONRECT]++; }
			}
			if (mhit) rts_why_hit++;
			else if (rts_gd) rts_why_gd++;
		}
		if (hit) {
			rts_n++; rts_n_dstb++;
			if (!mhit && rts_gd && !gx2_rtsync_dstball) rts_n_gd++;
			return 1;
		}
		dsk = 1;
	}
	if (gx2_rtsync_read > 0 && rts_smode) {
		hit = rts_gd || (rts_any && rts_smode == 2);
		if (!hit && rts_any && rts_smode == 1)
			for (int i = 0; i < rts_nsr && !hit; i++) {
				int c[4]; rts_cells(rts_sr[i], c);
				hit = bmp_any(rts_map, RTS_CW / 32, c[0], c[1], c[2], c[3]);
			}
		if (hit) {
			rts_n++; rts_n_rd++;
			if (rts_gd) rts_n_gd++;
			return 1;
		}
	}
	if (dsk) rts_n_dstb_skip++;
	rts_skip++;
	return 0;
}
static int gx2_rtsinjskip = -1;
static unsigned rts_injc, rts_injskipped;
static int rts_decide(void)
{
	int r = rts_decide0();
	if (r && gx2_rtsinjskip > 0 && ++rts_injc % 8 == 0) { rts_injskipped++; r = 0; }
	if (gx2_rtscls > 0) rts_cls_after(r);
	return r;
}
static struct { int line; unsigned n; } rts_hl[48];
static void rts_hl_add(int line)
{
	int fre = -1, mn = 0;
	for (int i = 0; i < 48; i++) {
		if (rts_hl[i].line == line) { rts_hl[i].n++; return; }
		if (rts_hl[i].n == 0 && fre < 0) fre = i;
		if (rts_hl[i].n < rts_hl[mn].n) mn = i;
	}
	int k = fre >= 0 ? fre : mn;
	rts_hl[k].line = line; rts_hl[k].n = 1;
}
static void rts_hl_print(void)
{
	SysPrintf("[rtsync] other:");
	for (int t = 0; t < 8; t++) {
		int b = -1;
		for (int i = 0; i < 48; i++) if (rts_hl[i].n && (b < 0 || rts_hl[i].n > rts_hl[b].n)) b = i;
		if (b < 0) break;
		SysPrintf(" L%d=%u", rts_hl[b].line, rts_hl[b].n);
		rts_hl[b].n = 0;
	}
	SysPrintf("\n");
	memset(rts_hl, 0, sizeof rts_hl);
}
static void rts_post(int synced, int line)
{
	if (gx2_addlay > 0 && rts_track) al_post();
	if (rts_track) {
		if (gx2_rts1 > 0) rts1_post(synced);
		if (gx2_rtscls > 0) rts_cls_post(synced);
		if (synced && (rts_any || rts_gd)) {
			memset(rts_map, 0, sizeof rts_map); rts_any = 0; rts_gd = 0;
		}
		if (rts_wmode == 0) { rts_gd = 1; if (rts_gsite == 1) rts_gd_ev_mf++; else { rts_gd_ev++; rts_hl_add(line); } }
		else if (rts_wmode == 1) {
			int c[4]; rts_cells(rts_wr, c);
			if (c[2] > c[0] && c[3] > c[1]) {
				bmp_or(rts_map, RTS_CW / 32, c[0], c[1], c[2], c[3]);
				rts_any = 1;
			}
		}
	}
	rts_need = 0; rts_smode = 0; rts_wmode = 0; rts_dhas = 0; rts_gsite = 0; rts_wop = 0; rts_wpart = 0;
	if (gx2_rtsdg > 0) { rts_wcls = RWC_NONOP; rts_shc = RSC_OTHER; rts_dvo = 0; }
}
static void gx2_rtsync_init(void)
{
	extern int wiiu_cfg_has(const char *);
	gx2_rtsync = OSGetCodegenCore() != 0;
	gx2_rtsync_read = gx2_rtsync > 0;
	rts_track = gx2_rtsync > 0;
	gx2_rts1 = rts_track;
	rts1_clear(&rtl_rt);
	SysPrintf("[rtsync] B1 (exact write rects for the dstb decision) %s\n", gx2_rts1 ? "on" : "off (no rtsync)");
	rts_hook(RTH_INIT);
	SysPrintf("[gx2gpu] rtsync %s\n", gx2_rtsync ? "on" : "off");
	SysPrintf("[gx2gpu] rtsync scope=%s\n", !gx2_rtsync ? "off" :
		gx2_rtsync_all ? "all" : gx2_rtsync_read ? "rtread" : "dstb");
}
#define OP_RT1() (gx2_mirt1 > 0 ? &o_mirror : &o_vovr)
static int gx2_noidx = -1;
static int gx2_nofb = -1;
static int gx2_nofbinv = 1;
static int s_opsc_dirty = 1;
static GX2PixelShader *o_ps, *o_psf, *o_psfn;
static GX2PixelShader *o_psv1;
static int gx2_opv1 = -1;
static GX2PixelShader *o_psv1sv, *o_psv1sn;
static int gx2_v1skip, v1s_par, gx2_v1sdry, gx2_v1sxchk, gx2_v1sxinj, gx2_v1sprof;
static GX2PixelShader *o_psv1b, *o_psv1t, *o_psv1bt;
static int gx2_opv1b, gx2_opv1t;
static GX2PixelShader *o_psv1e;
static int gx2_opv1e;
static uint32_t s_v1e_n, s_v1e_all;
static uint64_t s_v1e_area;
static uint32_t s_v1x_b, s_v1x_t, s_v1x_bt;
static GX2PixelShader *o_psv0m;
static int gx2_opv0m = -1, gx2_opv0d;
static uint32_t s_v0m_e, s_v0m_t;
static uint64_t s_v0m_area;
static GX2PixelShader *o_psv1fa;
static int gx2_opv1fa = -1;
static GX2PixelShader *o_psv1fasv, *o_psv1fasn;
static GX2PixelShader *o_psv1fab, *o_psv1fabsv, *o_psv1fabsn;
static int gx2_opv1fab = -1;
static uint32_t s_v1fab_e, s_v1fab_t;
static uint64_t s_v1fab_area;
static unsigned v1fab_n[3];
static int gx2_v1fas, gx2_rts0;
static GX2PixelShader *o_psv1fx[2][3];
static int gx2_v1fx;
static uint32_t s_v1fx_t, s_v1fx_k4, s_v1fx_dith, s_v1fx_band;
static int is_v1fx_ps(const GX2PixelShader *p)
{
	for (int b = 0; b < 2; b++) for (int i = 0; i < 3; i++) if (o_psv1fx[b][i] && o_psv1fx[b][i] == p) return 1;
	return 0;
}
static GX2PixelShader *o_psu0, *o_psv0mh;
static int gx2_opu0, gx2_opv0mh;
static uint32_t s_u0_e, s_u0_t, s_u0_ops, s_v0mh_e, s_v0mh_t, s_v0mh_ops;
static uint64_t s_u0_area, s_v0mh_area;
static int op_ps_is_variant(const GX2PixelShader *p)
{
	GX2PixelShader *const *const one[] = {
		&o_psf, &o_psfn, &o_psv1, &o_psv1sv, &o_psv1sn, &o_psv1b, &o_psv1t, &o_psv1bt, &o_psv1e, &o_psv0m,
		&o_psv1fa, &o_psv1fasv, &o_psv1fasn, &o_psv1fab, &o_psv1fabsv, &o_psv1fabsn, &o_psu0, &o_psv0mh };
	if (!p) return 0;
	for (unsigned i = 0; i < sizeof one / sizeof one[0]; i++) if (*one[i] == p) return 1;
	return is_v1fx_ps(p);
}
static unsigned v1fas_n[3];
static uint32_t s_v1fa_e, s_v1fa_t, s_v1fa_mfn, s_v1fa_rej_tw, s_v1fa_rej_tg, s_v1fa_rej_mf, s_v1fa_d35;
static uint64_t s_v1fa_area;
static void untex_print(const char *when)
{
	SysPrintf("[u0] elig=%u taken=%u ops=%u area=%llu psxpx (%s, %s)\n", s_u0_e, s_u0_t, s_u0_ops, (unsigned long long)s_u0_area, (gx2_opu0 > 0 && gx2_preval <= 0) ? "on" : "off", when);
	SysPrintf("[v0mh] elig=%u taken=%u ops=%u area=%llu psxpx (%s, %s)\n", s_v0mh_e, s_v0mh_t, s_v0mh_ops, (unsigned long long)s_v0mh_area, (gx2_opv0mh > 0 && gx2_opv0m > 0 && gx2_preval <= 0) ? "on" : "off", when);
	s_u0_e = s_u0_t = s_u0_ops = s_v0mh_e = s_v0mh_t = s_v0mh_ops = 0; s_u0_area = s_v0mh_area = 0;
}
static void v1fa_print(const char *when)
{
	SysPrintf("[v1fa] eligible=%u taken=%u area=%llu psxpx rej_mf=0x%x rej_mf_n=%u d35=%u rej_tw=%u rej_tg=%u band_e=%u band_t=%u band_area=%llu (%s, %s)\n",
		s_v1fa_e, s_v1fa_t, (unsigned long long)s_v1fa_area, s_v1fa_rej_mf, s_v1fa_mfn, s_v1fa_d35, s_v1fa_rej_tw, s_v1fa_rej_tg,
		s_v1fab_e, s_v1fab_t, (unsigned long long)s_v1fab_area,
		gx2_opv1fa > 0 ? "on" : "off", when);
	s_v1fa_e = s_v1fa_t = s_v1fa_d35 = s_v1fa_mfn = s_v1fa_rej_tw = s_v1fa_rej_tg = s_v1fa_rej_mf = 0; s_v1fa_area = 0;
	s_v1fab_e = s_v1fab_t = 0; s_v1fab_area = 0;
	SysPrintf("[v1fx] taken=%u k4=%u dith=%u band=%u (%s, %s)\n", s_v1fx_t, s_v1fx_k4, s_v1fx_dith, s_v1fx_band, gx2_v1fx > 0 ? "on" : "off", when);
	s_v1fx_t = s_v1fx_k4 = s_v1fx_dith = s_v1fx_band = 0;
}
static uint64_t s_v1_area, s_v1_area_all;
static uint32_t s_v1_n, s_v1_n_all;
static const GX2PixelShader *s_ps_cur;
static int gx2_opfast = -1;
static uint32_t s_tw_variant;
static uint32_t s_tw_v1;
static uint32_t s_tw_ubershader;
static uint64_t s_opmix_area[5];
static uint32_t s_opmix_n[5];
int wiiu_gx2gpu_opfast(void) { return gx2_opfast > 0; }
static void opsc_dirty(void);
static int gx2_dcbz = -1;
int wiiu_gx2gpu_dcbz(void)
{
	if (gx2_dcbz < 0) {
		gx2_dcbz = OSGetCodegenCore() != 0;
	}
	return gx2_dcbz;
}
static inline void dcbz_range(void *a, void *b)
{
	uintptr_t p = ((uintptr_t)a + 31u) & ~(uintptr_t)31u;
	uintptr_t e = (uintptr_t)b & ~(uintptr_t)31u;
	for (; p < e; p += 32)
		__asm__ volatile("dcbz 0,%0" : : "r"(p) : "memory");
}
static int s_opsc_blend = -1, s_opsc_btex = -1, s_opsc_atest = -1;
static int s_opsc_sc[4] = { -1, -1, -1, -1 };
static int o_vyshift;
static int gx2_hishot = 1;
static int gx2_hires = 1, gx2_hshift = 0;
static int gx2_hires_user = 1, gx2_scale_force = 0;
static int gx2_vres = 1, gx2_vshift = 0;
static inline unsigned gx2_scale_bits(void) { return (unsigned)((gx2_hshift << 6) | (gx2_vshift << 17)); }
static inline int gx2_scale_k4(void) { return gx2_hshift == 2 && gx2_vshift == 2; }
static int gx2_force_x = 0, gx2_force_y = 0;
#define PA_MAX_W 1800
#define PA_MAX_H 1350
static int peraxis_on(void)
{
	static int s_pa = -1;
	if (s_pa < 0) { s_pa = 1; SysPrintf("[gx2gpu] per-axis scale on (default): <= %d x %d render px per axis\n", PA_MAX_W, PA_MAX_H); }
	return s_pa;
}
static int pa_axis(int px, int maxpx, int cap)
{
	int f = cap;
	while (f > 1 && px * f > maxpx) f >>= 1;
	return f;
}
static volatile int gx2_menu_req;
static int gx2_hires_menu;
void wiiu_gx2gpu_menu_scale(int v) { if (v == 1 || v == 2 || v == 4) gx2_menu_req = v; }
static uint32_t texgrid_bits(void)
{
	return 0u;
}
static int bias_disabled(void);
static int bias_on(void)
{
	if (bias_disabled())
		return 0;
	if (gx2_hires == 1)
		return 1;
	return 0;
}
int wiiu_gx2gpu_bias(void) { return bias_on(); }
int wiiu_gx2gpu_hires(void) { return gx2_hires; }
int wiiu_gx2gpu_vres(void) { return gx2_vres; }
static uint32_t gx2_rt_mem2 = 0;
static GX2Sampler g_samp;
static OSTime set_ts[2];
extern int gx2_vsel, gx2_vsel3;
static OSTime vs_ts[3];
static unsigned vs_rg[3], vs_sub[3], vs_st[3], vs_rgc, vs_turns, vs_miss, vs_nsub;
void wiiu_gx2_vsel_turn(int v)
{
	v %= 3;
	unsigned prev = vs_rg[v];
	if (prev && vs_sub[v] == prev) {
		vs_nsub++;
		if (vs_st[v] != prev && vs_miss++ < 8)
			SysPrintf("[vsel3] MISS v=%d gen=%u st=%u (submitted, never stamped)\n",
				  v, prev, vs_st[v]);
	}
	vs_rg[v] = ++vs_rgc;
	if ((++vs_turns % 600) == 0)
		SysPrintf("[vsel3] turns=%u submitted=%u miss=%u\n",
			  vs_turns, vs_nsub, vs_miss);
}
static int vsel3_live(void)
{
	return gx2_vsel3 > 0;
}
static void gx2_set_wait(int sel)
{ if (!vsel3_live()) return;
	if (gx2_on_cemu < 0) gx2_on_cemu = (OSGetCodegenCore() == 0);
	if (gx2_on_cemu) return; OSTime w0 = OSGetSystemTime();
	if (set_ts[sel & 1] && GX2GetRetiredTimeStamp() < set_ts[sel & 1]) GX2WaitTimeStamp(set_ts[sel & 1]);
	if (gx2_dlts > 0 && setw_n < 60) {
		setw_wait[setw_n] = (unsigned)wiiu_tb_us(OSGetSystemTime() - w0);
		setw_age[setw_n] = set_t[sel & 1] ? (unsigned)wiiu_tb_us(w0 - set_t[sel & 1]) : 0;
		setw_drain += set_src[sel & 1] == 1;
		setw_n++;
	}
}
static int g_state;
static int gx2_hires_resolve(int *src);
int wiiu_gx2gpu_user_scale(void) { return gx2_hires_menu ? gx2_hires_menu : g_state > 0 ? gx2_hires_user : gx2_hires_resolve(NULL); }

unsigned long long wiiu_gx2vram_us;
unsigned long long wiiu_gx2vscan_us;
unsigned long long wiiu_gx2up_body_us, wiiu_gx2up_full_us;
static uint64_t mh_ext[2][VRAM_H], mh_hash[2][VRAM_H];
static uint64_t wro_ext[2][VRAM_H], wro_hash[2][VRAM_H];
static uint64_t mid_dirty[2][8];
static int s_bx0_p[2][128], s_bx1_p[2][128], s_mrg_band[2],
	   s_mrg_burst[2];
static int s_fp0[2][128], s_fp1[2][128];
static int s_ph[2], s_tt[2], s_lrun[2];
static volatile unsigned s_upl_seq;
static unsigned s_upl_seen[2];
static int s_drmrgfull = -1;

static GX2ColorBuffer o_fb;
static GX2Texture o_fbt;
static GX2ColorBuffer o_mirror;
static GX2Texture o_mirror_t;
static GX2ColorBuffer o_vovr;
static GX2Texture o_vovr_t;
static GX2ColorBuffer o_stage;
static GX2Texture o_stage_t;
static GX2ColorBuffer o_mask;
static GX2Texture o_mask_t;
static int gx2_mskp = 0;
#include "gx2_x10.h"
static gx2_x10_t s_x10;
static int gx2_nocmk = -1;
extern uint32_t OSGetCoreId(void);
static int mskp_on_c[3];
#define mskp_on mskp_on_c[OSGetCoreId() % 3]
static uint32_t gx2_mgen = 0, mgen_bits = 0;
static void mskp_rt_at(int on, int ln);
#define mskp_rt(on) mskp_rt_at((on), __LINE__)
enum { AWR_B1V, AWR_B0V, AWR_B2M, AWR_B0M, AWR_CM, AWR_W, AWR_KINDS };
static int awr_ov[3];
static void awr_note(int line, int kind, int a, int b) { (void)line; (void)kind; (void)a; (void)b; }
static void awr_cb(int line, const GX2ColorBuffer *cb, int rt) { (void)line; (void)cb; (void)rt; }
static GX2Texture o_park_t;
static int o_park_ok;
#define OVR_H   (VRAM_H * 2 + 1)
#define OVR_MAX 8192
static float ovr_xy[2][OVR_MAX * 2], ovr_uv[2][OVR_MAX * 2] __attribute__((aligned(64)));
static GX2VertColor ovr_col[2][OVR_MAX] __attribute__((aligned(64)));
static float ovr_prm[2][OVR_MAX * 12 + 64] __attribute__((aligned(64)));
static int o_ovr_n;
static int o_ovr_pts, o_ovr_fl;
static int o_ovr_cpu_y0, o_ovr_cpu_y1;
static int gx2_ovrcpu = -1;
static int gx2_novovr = 0;
static int gx2_fullinv = -1;
static int gx2_dcflush = -1;
static int gx2_attrpc = -1;
static int gx2_weinvpc = -1;
static int gx2_aflush = -1;
static int gx2_texrot = -1;
static int gx2_drfast = -1;
void wiiu_gx2gpu_drfast(int on) { gx2_drfast = !!on;
	SysPrintf("[gx2] drfast -> %d\n", gx2_drfast); }
static int gx2_mkbatch = -1;
void wiiu_gx2gpu_mkbatch(int on) { gx2_mkbatch = !!on;
	SysPrintf("[gx2] mkbatch -> %d\n", gx2_mkbatch); }
static int s_mk_defer;
static void ovr_clear(void);
static void gv_flush_dirty(void);
static GX2Texture *rep_tex(void);
static void gv_dirty_rows(int y0, int y1);
static uint64_t gv_dirty[2][8];
static uint64_t gv_foreign[2][8];
static void gv_foreign_reset(int b);
static int dr_sync_pending;
static uint16_t wro_x0[2][VRAM_H], wro_x1[2][VRAM_H];
typedef struct {
	uint8_t pad_fb_sampmap[63164];
	uint32_t fb_sampmap[(VRAM_W / 4) * (VRAM_H / 4) / 32];
	uint32_t fb_stpmap[VRAM_W * VRAM_H / 32];
	uint8_t pad_vovr_fresh[540];
	uint32_t vovr_fresh[VRAM_W * VRAM_H / 32];
	uint8_t pad_fb_mfresh[33448];
	uint32_t fb_mfresh[VRAM_W * VRAM_H / 32];
	uint8_t pad_fb_unsynced[152];
	uint32_t fb_unsynced[VRAM_W * VRAM_H / 32];
	uint8_t pad_vram_prev[12];
	uint16_t vram_prev[VRAM_W * VRAM_H];
	uint8_t pad_fb_ovrmark[4316];
	uint32_t fb_ovrmark[(VRAM_W / 4) * (VRAM_H / 4) / 32];
	ovl_map_t ovr_r2m;
	uint8_t pad_vram_sync[8432 + (VRAM_W / 4) * (VRAM_H / 4) / 8 - sizeof(ovl_map_t)];
	uint16_t vram_sync[VRAM_W * VRAM_H];
	uint32_t po_bits[VRAM_W * VRAM_H / 32];
	uint32_t dr_tight[(VRAM_W / 4) * (VRAM_H / 4) / 32];
	uint32_t dt_stale[2][(VRAM_W / 4) * (VRAM_H / 4) / 32];
	ovl_map_t v1s_ovm;
} gx2_hot_t;
_Static_assert(offsetof(gx2_hot_t, vram_sync) - offsetof(gx2_hot_t, ovr_r2m) == 8432 + (VRAM_W / 4) * (VRAM_H / 4) / 8, "ovr_r2m must not move vram_sync");
_Static_assert(offsetof(gx2_hot_t, ovr_r2m) % 8 == 0, "ovr_r2m alignment");
static int dr_tight_valid, dr_tight_fresh;
static gx2_hot_t *gx2_hotp;
static void gx2_hot_alloc(void)
{
	if (gx2_hotp) return;
	gx2_hotp = (gx2_hot_t *)memalign(65536, sizeof(gx2_hot_t));
	if (gx2_hotp) memset(gx2_hotp, 0, sizeof(gx2_hot_t));
}
__attribute__((constructor)) static void gx2_hot_ctor(void) { gx2_hot_alloc(); }
#define fb_sampmap (gx2_hotp->fb_sampmap)
#define dr_tight (gx2_hotp->dr_tight)
#define dt_stale (gx2_hotp->dt_stale)
#define v1s_ovm (gx2_hotp->v1s_ovm)
static void v1s_zero(void);
static int dt_stale_any[2];
static int dt_stale_nb[2];
#define fb_stpmap (gx2_hotp->fb_stpmap)
#define vovr_fresh (gx2_hotp->vovr_fresh)
#define fb_mfresh (gx2_hotp->fb_mfresh)
#define fb_unsynced (gx2_hotp->fb_unsynced)
#define vram_prev (gx2_hotp->vram_prev)
#define fb_ovrmark (gx2_hotp->fb_ovrmark)
#define ovr_r2m (gx2_hotp->ovr_r2m)
#define vram_sync (gx2_hotp->vram_sync)
#define po_bits (gx2_hotp->po_bits)
static int po_old = -1, po_cnt = 0; static inline int po_on(void) { return po_old <= 0; }
static void po_cfg(void) {
	if (po_old < 0) { po_old = 0; po_cnt = 0; SysPrintf("[gx2gpu] marker poison: cell bits\n"); }
}
static void po_span(int y, int x0, int x1, int set)
{
	uint32_t *row = po_bits + y * (VRAM_W / 32);
	while (x0 < x1 && (x0 & 31)) { uint32_t m = 1u << (x0 & 31); if (set) row[x0 >> 5] |= m; else row[x0 >> 5] &= ~m; x0++; }
	while (x0 + 32 <= x1) { row[x0 >> 5] = set ? ~0u : 0u; x0 += 32; }
	while (x0 < x1) { uint32_t m = 1u << (x0 & 31); if (set) row[x0 >> 5] |= m; else row[x0 >> 5] &= ~m; x0++; }
}
static inline int po_test(int y, int x) { return (po_bits[y * (VRAM_W / 32) + (x >> 5)] >> (x & 31)) & 1; }
static unsigned long long po_n_set, po_n_forced, po_n_oldeq, po_n_reads;
static void po_report(const char *where)
{
	static unsigned calls; static int first = 1;
	if (first) { first = 0; SysPrintf("[poison] path at first replay (%s): %s\n", where, po_on() ? "cell bits" : "per-pixel values (gx2poisonold)"); }
	if (!po_cnt || ++calls % 60) return;
	SysPrintf("[poison] %s: per 60 replays: cells marked %llu, marker reads %llu, re-emitted only by the bit %llu, marked-but-equal (old path) %llu\n",
		po_on() ? "bits" : "old", po_n_set, po_n_reads, po_n_forced, po_n_oldeq);
	po_n_set = po_n_forced = po_n_oldeq = po_n_reads = 0;
}
static void po_rect(int x0, int y0, int x1, int y1, int set)
{
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > VRAM_W) x1 = VRAM_W;
	if (y1 > VRAM_H) y1 = VRAM_H;
	for (int y = y0; y < y1; y++) po_span(y, x0, x1, set);
}
static int vram_prev_valid;
static const uint16_t *pend_vram;
static int pend_buf, pend_seed;
static int pend_fx0, pend_fy0, pend_fx1, pend_fy1;
static void dr_sync_state_reset(void)
{
	dr_sync_pending = 0;
	pend_vram = NULL;
	pend_seed = 0;
	memset(wro_x0, 0, sizeof wro_x0);
	memset(wro_x1, 0, sizeof wro_x1);
	memset(mid_dirty, 0, sizeof mid_dirty);
	memset(mh_ext, 0, sizeof mh_ext);
	memset(mh_hash, 0, sizeof mh_hash);
	memset(wro_ext, 0, sizeof wro_ext);
	memset(wro_hash, 0, sizeof wro_hash);
	memset(s_bx0_p, 0, sizeof s_bx0_p);
	memset(s_bx1_p, 0, sizeof s_bx1_p);
	memset(s_mrg_band, 0, sizeof s_mrg_band);
	memset(s_mrg_burst, 0, sizeof s_mrg_burst);
	memset(s_ph, 0, sizeof s_ph);
	memset(s_tt, 0, sizeof s_tt);
	memset(s_lrun, 0, sizeof s_lrun);
	s_upl_seen[0] = s_upl_seen[1] = s_upl_seq;
	for (int b = 0; b < 2; b++)
		for (int i = 0; i < 128; i++)
			s_fp0[b][i] = VRAM_W, s_fp1[b][i] = 0;
	gv_foreign_reset(0);
	gv_foreign_reset(1);
}
static int o_ovr_site[6]; static GX2PixelShader *p_ps;
static int o_fb_seeded; int o_fb_need_sync;

static int gpu_init_ops(void);
static int stage_init(void);
static GX2ContextState *o_ctx;
static void gz_flush(void); static int gz_n;
static int gx2_drain = -1;
static int we_marshal(void);
static inline int x10_marshal(void) { return (s_x10.on && !s_x10.armed) ? we_marshal() : 0; }
static inline int x10_rt2(void) { return gx2_x10_rt2(&s_x10, gx2_mskp, x10_marshal()); }
void wiiu_gx2_ctx_drain(void)
{
	GT_GUARD();
	if (gx2_drain <= 0 || !o_ctx || gx2_on_cemu || we_marshal())
		return;
	uint32_t sz = o_ctx->shadowDisplayListSize;
	if (!sz) return;
	if (sz > sizeof(o_ctx->shadowDisplayList))
		sz = sizeof(o_ctx->shadowDisplayList);
	if (!GX2GetDisplayListWriteStatus()) {
		GX2CopyDisplayList(o_ctx->shadowDisplayList, sz);
		o_ctx->shadowDisplayListSize = 0;
	}
}
void wiiu_gx2_ctx_drain_reset(void)
{
	if (gx2_drain > 0 && o_ctx && !gx2_on_cemu)
		o_ctx->shadowDisplayListSize = 0;
}
#define BL_RING_VERTS (6 * 1024)
static float bl_xy[3][BL_RING_VERTS * 2] __attribute__((aligned(64)));
static float bl_uv[3][BL_RING_VERTS * 2] __attribute__((aligned(64)));
static int   bl_pos[3];
static int   bl_lim[3];
static void blit_tex_quad(GX2ColorBuffer *cbuf,
	GX2Texture *tex, GX2PixelShader *ps,
	float dx0, float dy0, float dx1, float dy1,
	int sx, int sy, int sw, int sh);
static void marker_sync_rect(int mx, int my, int mw, int mh, int all,
			     const uint16_t *cov, int cov_h,
			     const GX2Op *mop);

static void gfd_keep_rb(GX2RBuffer *dst, const GX2RBuffer *mine)
{
	static int said;
	if (!said) {
		said = 1;
		SysPrintf("[gx2gpu] gfd header copy: gx2rBuffer.buffer %p -> %p "
			  "(restored)\n", mine->buffer, dst->buffer);
	}
	*dst = *mine;
}

static GX2VertexShader *load_vs(uint32_t idx, const void *gsh)
{
	GT_GUARD();
	uint32_t hs = GFDGetVertexShaderHeaderSize(idx, gsh);
	uint32_t ps = GFDGetVertexShaderProgramSize(idx, gsh);
	GX2VertexShader *s;
	GX2RBuffer rb;
	BOOL ok;
	void *prog;
	if (!hs || !ps) return NULL;
	s = memalign(0x40, hs);
	if (!s) return NULL;
	s->gx2rBuffer.flags = GX2R_RESOURCE_BIND_SHADER_PROGRAM |
	                      GX2R_RESOURCE_USAGE_CPU_READ |
	                      GX2R_RESOURCE_USAGE_CPU_WRITE |
	                      GX2R_RESOURCE_USAGE_GPU_READ;
	s->gx2rBuffer.elemSize = ps;
	s->gx2rBuffer.elemCount = 1;
	s->gx2rBuffer.buffer = NULL;
	if (!GX2RCreateBuffer(&s->gx2rBuffer)) { free(s); return NULL; }
	prog = GX2RLockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
	rb = s->gx2rBuffer;
	ok = GFDGetVertexShader(s, prog, idx, gsh);
	gfd_keep_rb(&s->gx2rBuffer, &rb);
	if (!ok) {
		GX2RUnlockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
		GX2RDestroyBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
		free(s);
		return NULL;
	}
	GX2RUnlockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, s->program, s->size);
	return s;
}

static GX2PixelShader *load_ps(uint32_t idx, const void *gsh)
{
	GT_GUARD();
	uint32_t hs = GFDGetPixelShaderHeaderSize(idx, gsh);
	uint32_t ps = GFDGetPixelShaderProgramSize(idx, gsh);
	GX2PixelShader *s;
	GX2RBuffer rb;
	BOOL ok;
	void *prog;
	if (!hs || !ps) return NULL;
	s = memalign(0x40, hs);
	if (!s) return NULL;
	s->gx2rBuffer.flags = GX2R_RESOURCE_BIND_SHADER_PROGRAM |
	                      GX2R_RESOURCE_USAGE_CPU_READ |
	                      GX2R_RESOURCE_USAGE_CPU_WRITE |
	                      GX2R_RESOURCE_USAGE_GPU_READ;
	s->gx2rBuffer.elemSize = ps;
	s->gx2rBuffer.elemCount = 1;
	s->gx2rBuffer.buffer = NULL;
	if (!GX2RCreateBuffer(&s->gx2rBuffer)) { free(s); return NULL; }
	prog = GX2RLockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
	rb = s->gx2rBuffer;
	ok = GFDGetPixelShader(s, prog, idx, gsh);
	gfd_keep_rb(&s->gx2rBuffer, &rb);
	if (!ok) {
		GX2RUnlockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
		GX2RDestroyBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
		free(s);
		return NULL;
	}
	GX2RUnlockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, s->program, s->size);
	for (int t = 0; t < 8; t++)
		if ((s->regs.cb_shader_mask >> (4 * t)) & 0xFu)
			s->regs.cb_shader_control |= 1u << t;
	return s;
}

static int attr_loc(const GX2VertexShader *vs, const char *name, int dflt)
{
	for (uint32_t i = 0; i < vs->attribVarCount; i++)
		if (!strcmp(vs->attribVars[i].name, name))
			return (int)vs->attribVars[i].location;
	return dflt;
}

static int fb_xrow(void)
{
	return 1;
}
static uint8_t *vr_bounce;
static size_t vr_bounce_sz;
static unsigned g_init_n, g_init_fail_n, g_reacq_n;
static int gx2_fellback;
int wiiu_gx2gpu_fellback(void) { return gx2_fellback; }
static int gx2w_cooldown;
static int wcool_next = 2, wcool_streak, wcool_reacq;
static unsigned wcool_cool_rep, wcool_resets;
static int wcool_flat = -1;
static int sw_ser_pend; static int sw_ser_lo = 0x7fffffff, sw_ser_hi;
static unsigned sw_stgho, sw_rrw, sw_serwk; static int sw_stgho_need(int sel);
static int stg_force1168, stg_nocpy, stg_gcopy2x, stg_cfg_done;
static int sw_stg_ready(void);
#define SW_STG_ROWS 4096
static int sw_gpu_avail(void);
static int wcool_mode(void)
{
	if (wcool_flat < 0) {
		wcool_flat = 0; SysPrintf("[gx2w] wcool adaptive (2..120, reset on restore)\n");
	}
	return wcool_flat;
}
static void wcool_reset(void)
{
	if (wcool_reacq) {
		wcool_reacq = 0; wcool_next = 2; wcool_streak = 0;
		if (gx2w_cooldown < 3) gx2w_cooldown = 3;
		return;
	}
	if (wcool_mode()) return;
	if (gx2w_cooldown || wcool_next != 2) wcool_resets++;
	gx2w_cooldown = 0; wcool_next = 2; wcool_streak = 0;
}
static void gx2gpu_free_ops_set(void);
extern void *WIIU_GfxHeap_MEM1Alloc(uint32_t align, uint32_t size);
extern void WIIU_GfxHeap_MEM1Free(void *block);
static void *o_fb_m1;
static int o_fb_m1_lost;
static int o_fb_reseed;
static void *o_fb_bak;
static int o_fb_restore;
static int o_fb_bpp = 4;
static int fb16_be, fb16_sr, fb16_sg, fb16_sb;
static void gx2_bfb_mode_read(void) {
	gx2_bfb_mode = 1;
}
static const char *gx2_bfb_mode_name(void)
{
	return gx2_bfb_mode == 0 ? "off" : gx2_bfb_mode == 2 ? "all" : "auto";
} static void gx2_bfb_eval(void)
{ extern int gx2_nops, gx2_bfb_rec;
	gx2_blendfb = gx2_bfb_mode == 0 ? 0 : gx2_bfb_mode == 2 ? 1 : (o_fb_bpp == 2);
	if (gx2_nops == 0) gx2_bfb_rec = gx2_blendfb; }
int wiiu_gx2gpu_blendfb(void) { return gx2_blendfb < 0 ? 1 : gx2_blendfb; }
static inline uint16_t fb_word(const uint8_t *px)
{ if (o_fb_bpp == 4)
		return (uint16_t)((px[0] >> 3) | ((px[1] >> 3) << 5) | ((px[2] >> 3) << 10)); unsigned u = fb16_be ? ((unsigned)px[0] << 8 | px[1]) : ((unsigned)px[1] << 8 | px[0]);
	return (uint16_t)(((u >> fb16_sr) & 31u) | (((u >> fb16_sg) & 31u) << 5) | (((u >> fb16_sb) & 31u) << 10)); }
static inline void fb_rgb8(const uint8_t *px, uint8_t *o)
{
	if (o_fb_bpp == 4) { o[0] = px[0]; o[1] = px[1]; o[2] = px[2]; return; }
	uint16_t w = fb_word(px);
	o[0] = (uint8_t)((w & 31u) << 3); o[1] = (uint8_t)(((w >> 5) & 31u) << 3); o[2] = (uint8_t)(((w >> 10) & 31u) << 3);
}
static GX2ColorBuffer *wm1_cb; static GX2Texture *wm1_tex; static void *wm1_old;
static int wm1_state = -1;
void wiiu_gx2gpu_winmem1_by_sdl(void) { wm1_state = 3; }
int wiiu_wm1_hint_info;
void wiiu_gx2gpu_winmem1(void *cbv)
{
	{ static int said; if (!said) { said = 1; int v = wiiu_wm1_hint_info;
		SysPrintf("[gx2gpu] winmem1 hint at renderer creation: %s codegen core %d, gx2nowinmem1 %d, hint set %d, state %d\n", v ? "seen," : "NOT REACHED,", v ? (v / 100) % 10 : -1, v ? (v / 10) % 10 : -1, v ? v % 10 : -1, wm1_state); } }
	if (wm1_state == 3) { if (!cbv) return; GX2ColorBuffer *cb = (GX2ColorBuffer *)cbv; uint32_t a = (uint32_t)cb->surface.image;
		SysPrintf("[gx2gpu] winmem1: by SDL hint, window buffer %ux%u %u kB at %08x (%s)\n",
			  (unsigned)cb->surface.width, (unsigned)cb->surface.height, (unsigned)(cb->surface.imageSize >> 10),
			  (unsigned)a, (a >= 0xF4000000u && a < 0xF6000000u) ? "MEM1" : "MEM2");
		wm1_state = 4; return; }
	if (wm1_state < 0) { if (gx2_on_cemu < 0) gx2_on_cemu = (OSGetCodegenCore() == 0); wm1_state = 0; }
	if (wm1_state != 1 || !cbv) return;
	wm1_state = 2;
	GX2ColorBuffer *cb = (GX2ColorBuffer *)cbv;
	GX2Texture *tex = (GX2Texture *)((char *)cb - sizeof(GX2Texture));
	if (!cb->surface.image || tex->surface.image != cb->surface.image || tex->surface.imageSize != cb->surface.imageSize) {
		SysPrintf("[gx2gpu] winmem1: SDL record layout not as expected, window buffer stays in MEM2\n"); wm1_state = 0; return; }
	void *blk = WIIU_GfxHeap_MEM1Alloc(cb->surface.alignment, cb->surface.imageSize);
	if (!blk) { SysPrintf("[gx2gpu] winmem1: MEM1 alloc of %u kB failed, window buffer stays in MEM2\n",
			      (unsigned)(cb->surface.imageSize >> 10)); return; }
	wiiu_gx2_ctx_drain(); GX2DrawDone();
	memcpy(blk, cb->surface.image, cb->surface.imageSize);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, blk, cb->surface.imageSize);
	wm1_cb = cb; wm1_tex = tex; wm1_old = cb->surface.image;
	tex->surface.image = (uint8_t *)blk; cb->surface.image = (uint8_t *)blk;
	GX2InitTextureRegs(tex); GX2InitColorBufferRegs(cb);
	SysPrintf("[gx2gpu] winmem1: window buffer %ux%u %u kB %08x -> MEM1 %08x\n", (unsigned)cb->surface.width,
		  (unsigned)cb->surface.height, (unsigned)(cb->surface.imageSize >> 10), (unsigned)(uintptr_t)wm1_old,
		  (unsigned)(uintptr_t)blk);
}
static void *winmem1_putback(void)
{
	if (!wm1_cb) return NULL;
	void *blk = wm1_cb->surface.image;
	wm1_tex->surface.image = (uint8_t *)wm1_old; wm1_cb->surface.image = (uint8_t *)wm1_old;
	GX2InitTextureRegs(wm1_tex); GX2InitColorBufferRegs(wm1_cb);
	wm1_cb = NULL;
	return blk;
}
void wiiu_gx2gpu_winmem1_restore(void) { winmem1_putback(); wm1_state = 0; }
enum { RP_FB, RP_MIR, RP_MSK, RP_VOVR, RP_STG, RP_N }; static struct { void *mem; uint32_t cap, nd; unsigned grows, reuses; } rt_pool[RP_N];
static int rt_pool_on(void) {
	static int v = -1;
	if (v < 0) { v = 1; SysPrintf("[gx2gpu] render-target pool ON\n"); }
	return v;
}
static int msktile_on(void)
{
	return 1;
}
#define HP_U(x) ((unsigned)(uintptr_t)(x))
#define RTP_MASK 0x1fffffu
#define RTP_NONE 0xffffffffu
static int rtplace_off, rtplace_ov = 1, rtplace_pad_id; static unsigned rtplace_mi_a, rtplace_mi_u, rtplace_mi_f, rtplace_pads, rtplace_ok = 1, rtplace_anchor_ok = 1;
static void *rtplace_pad[16]; static int rtplace_npad;
static uint32_t rtplace_target(int id)
{
	switch (id) {
	case RP_STG: return rtplace_ov ? 0x014d00u : 0x014e00u;
	case RP_MIR: return rtplace_ov ? 0x01af00u : 0x01b000u;
	case RP_MSK: return 0x01f800u;
	case RP_VOVR: return rtplace_ov ? 0x030100u : 0x02f900u;
	}
	return RTP_NONE;
}
#define RTP_DL(t) (rtplace_ov ? 0x040200u + 0x100u * (t) : 0x03fa00u + 0x100u * (t))
static void rtplace_mi(unsigned *a, unsigned *u, unsigned *f)
{
	struct mallinfo mi = mallinfo();
	*a = (unsigned)((unsigned long)mi.arena >> 10); *u = (unsigned)((unsigned long)mi.uordblks >> 10); *f = (unsigned)((unsigned long)mi.fordblks >> 10);
}
static void rtplace_shift(void)
{
}
static void rtplace_free(void *p, int ex) { if (ex) MEMFreeToDefaultHeap(p); else free(p); }
static void *rtplace_raw(uint32_t n, uint32_t al, int ex) { return ex ? MEMAllocFromDefaultHeapEx(n, al) : memalign(al, n); }
static void *rtplace_alloc(const char *nm, uint32_t sz, uint32_t al, uint32_t T, int ex, uint32_t *ndp)
{
	void *m = rtplace_raw(sz, al, ex), *m2;
	*ndp = 0;
	if (!m || T == RTP_NONE || rtplace_off) return m;
	for (int i = 0; i < 3; i++) {
		uint32_t nd = (T - (uint32_t)(uintptr_t)m) & RTP_MASK;
		if (nd % al) { rtplace_ok = 0; return m; }
		if (!nd) return m;
		rtplace_free(m, ex);
		m2 = rtplace_raw(sz + nd, al, ex);
		if (!m2) { rtplace_ok = 0; return rtplace_raw(sz, al, ex); }
		if ((((uint32_t)(uintptr_t)m2 + nd) & RTP_MASK) == T) { *ndp = nd; if (nd > 0x10000) ((void)0); return m2; }
		rtplace_free(m2, ex);
		m = rtplace_raw(sz, al, ex);
		if (!m) return NULL;
	}
	rtplace_ok = 0;
	return m;
}
static BOOL rt_create(GX2Surface *sf, GX2RResourceFlags fl, int id)
{
	if (!rt_pool_on()) return GX2RCreateSurface(sf, fl);
	GX2CalcSurfaceSizeAndAlignment(sf);
	uint32_t al = sf->alignment < 0x100 ? 0x100 : sf->alignment, T = rtplace_off ? RTP_NONE : rtplace_target(id);
	if (!rt_pool[id].mem || rt_pool[id].cap < sf->imageSize || (((uintptr_t)rt_pool[id].mem + rt_pool[id].nd) & (al - 1)) ||
	    (T != RTP_NONE && (((uint32_t)(uintptr_t)rt_pool[id].mem + rt_pool[id].nd) & RTP_MASK) != T)) {
		if (rt_pool[id].mem) MEMFreeToDefaultHeap(rt_pool[id].mem);
		rt_pool[id].mem = rtplace_alloc(id == RP_STG ? "stg" : id == RP_MIR ? "mir" : id == RP_MSK ? "msk" : "rt", sf->imageSize, al, T, 1, &rt_pool[id].nd);
		rt_pool[id].cap = rt_pool[id].mem ? sf->imageSize : 0;
		rt_pool[id].grows++;
		if (!rt_pool[id].mem) { rt_pool[id].nd = 0; return FALSE; }
	} else rt_pool[id].reuses++;
	return GX2RCreateSurfaceUserMemory(sf, (uint8_t *)rt_pool[id].mem + rt_pool[id].nd, NULL, fl);
}
static void rt_free(GX2Texture *t, GX2ColorBuffer *cb)
{
	if (t->surface.image)
		GX2RDestroySurfaceEx(&t->surface, 0);
	if (t == &o_fbt && o_fb_m1) { WIIU_GfxHeap_MEM1Free(o_fb_m1); o_fb_m1 = NULL; }
	if (t == &o_fbt && o_fb_bak) { free(o_fb_bak); o_fb_bak = NULL; o_fb_restore = 0; }
	memset(t, 0, sizeof *t);
	if (cb) memset(cb, 0, sizeof *cb);
}
static int rt_keep_zero(void)
{
	return 0;
}
static int rt_keep(GX2Texture *t, GX2ColorBuffer *cb, uint32_t w, uint32_t h)
{
	if (!t->surface.image)
		return 0;
	if (t->surface.width == w && t->surface.height == h) {
		if (rt_keep_zero()) {
			memset(t->surface.image, 0, t->surface.imageSize);
			GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
				t->surface.image, t->surface.imageSize);
		}
		return 1;
	}
	rt_free(t, cb);
	return 0;
}
static void vs_free(GX2VertexShader **s)
{
	if (!*s) return;
	if ((*s)->gx2rBuffer.buffer)
		GX2RDestroyBufferEx(&(*s)->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
	free(*s);
	*s = NULL;
}
static void ps_free(GX2PixelShader **s)
{
	if (!*s) return;
	if ((*s)->gx2rBuffer.buffer)
		GX2RDestroyBufferEx(&(*s)->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
	free(*s);
	*s = NULL;
}
static unsigned heap_inuse_kb(void)
{
	struct mallinfo mi = mallinfo();
	return (unsigned)((unsigned long)mi.uordblks >> 10);
}
static void gpu_free_shaders(void)
{
	vs_free(&g_vs);
	ps_free(&g_ps);
	ps_free(&p_ps);
	gx2gpu_free_ops_set();
	if (b_fetch_prog) { free(b_fetch_prog); b_fetch_prog = NULL; }
}
static void gpu_free_set(const char *why)
{
	unsigned kb0 = heap_inuse_kb();
	rt_free(&o_fbt, &o_fb);
	rt_free(&o_mirror_t, &o_mirror);
	rt_free(&o_mask_t, &o_mask);
	rt_free(&o_vovr_t, &o_vovr);
	rt_free(&o_stage_t, &o_stage);
	rt_free(&o_park_t, NULL);
	o_park_ok = 0;
	gpu_free_shaders();
	SysPrintf("[gx2gpu] rt freed (%s): heap in use %u -> %u KB\n",
		  why, kb0, heap_inuse_kb());
}

static void rtplace_anchor(void)
{
	rtplace_mi(&rtplace_mi_a, &rtplace_mi_u, &rtplace_mi_f);
	if (rtplace_off) return;
	uint32_t psz = (uint32_t)gx2_hires * (uint32_t)gx2_vres * (2u << 20), T = rtplace_target(RP_STG);
	if (psz < (1u << 20)) psz = 1u << 20;
	for (int i = 0; i < 4; i++) {
		void *pr = memalign(256, psz);
		if (!pr && psz > (1u << 20)) { psz = 1u << 20; pr = memalign(256, psz); }
		if (!pr) { rtplace_anchor_ok = 0; return; }
		uint32_t at = (uint32_t)(uintptr_t)pr & RTP_MASK, d = (T - at) & RTP_MASK;
		free(pr);
		if (!d) return;
		if (d < (1u << 20) + 0x200) d += 0x200000;
		void *pd = memalign(256, d - 0x100);
		if (!pd) { rtplace_anchor_ok = 0; return; }
		if (rtplace_npad < 16) rtplace_pad[rtplace_npad++] = pd;
		rtplace_pads++;
	}
	rtplace_anchor_ok = 0;
}
static int rtplace_retry_unplaced(void)
{
	if (rtplace_off || !rtplace_npad) return 0;
	for (int i = 0; i < rtplace_npad; i++) free(rtplace_pad[i]);
	rtplace_npad = 0; rtplace_off = 1;
	return 1;
}
static void rtplace_say(void)
{
	unsigned a, u, f; rtplace_mi(&a, &u, &f);
	struct { const char *n; void *p; unsigned t; } b[] = {
		{ "stg", o_stage_t.surface.image, rtplace_target(RP_STG) }, { "mir", o_mirror_t.surface.image, rtplace_target(RP_MIR) },
		{ "msk", o_mask_t.surface.image, rtplace_target(RP_MSK) }, { "vovr", o_vovr_t.surface.image, rtplace_target(RP_VOVR) } };
	int ok = 1;
	for (int i = 0; i < 4; i++) {
		unsigned lo = (unsigned)(uintptr_t)b[i].p & RTP_MASK;
		if (lo != b[i].t) ok = 0;
	}
	if (!rtplace_off && (!ok || !rtplace_ok)) ((void)0);
}
static void gpu_log_rt(void)
{
	SysPrintf("[gx2gpu] rt init=%u reacq=%u fb=%08x mir=%08x msk=%08x "
		  "vovr=%08x stage=%08x park=%08x inuse=%uKB\n",
		  g_init_n, g_reacq_n,
		  (unsigned)(uintptr_t)o_fbt.surface.image,
		  (unsigned)(uintptr_t)o_mirror_t.surface.image,
		  (unsigned)(uintptr_t)o_mask_t.surface.image,
		  (unsigned)(uintptr_t)o_vovr_t.surface.image,
		  (unsigned)(uintptr_t)o_stage_t.surface.image,
		  (unsigned)(uintptr_t)o_park_t.surface.image,
		  heap_inuse_kb());	if (rt_pool_on())
		SysPrintf("[gx2gpu] rt pool: fb %u/%u mir %u/%u msk %u/%u vovr %u/%u stg %u/%u (grows/reuses)\n",
			  rt_pool[RP_FB].grows, rt_pool[RP_FB].reuses, rt_pool[RP_MIR].grows, rt_pool[RP_MIR].reuses,
			  rt_pool[RP_MSK].grows, rt_pool[RP_MSK].reuses, rt_pool[RP_VOVR].grows, rt_pool[RP_VOVR].reuses,
			  rt_pool[RP_STG].grows, rt_pool[RP_STG].reuses);
}

extern int wiiu_gx2hires_parse(const char *, int, int, int *, int *);
static int gx2_hires_ref, gx2_hires_ref_said;
static char gx2_hires_ref_txt[40];
static int gx2_hires_resolve(int *src)
{
	static int v, s_src, have;
	if (!have) {
		extern const char *wiiu_cfg_get(const char *);
		const char *cv = wiiu_cfg_get("gx2hires");
		int present = 0, fv = 0;
		if (cv) present = 0;
		else { FILE *nf = fopen(
				WS_SD_ROOT "/gx2hires", "r");
		    if (nf) { present = 1;
			      if (fscanf(nf, "%d", &fv) != 1) fv = 0;
			      fclose(nf); } }
		v = wiiu_gx2hires_parse(cv, present, fv, &s_src, &gx2_hires_ref);
		if (gx2_hires_ref) {
			if (cv) snprintf(gx2_hires_ref_txt, sizeof gx2_hires_ref_txt, "gx2hires=%.20s", cv);
			else snprintf(gx2_hires_ref_txt, sizeof gx2_hires_ref_txt, "gx2hires file value %d", fv);
		}
		have = 1;
	}
	if (src) *src = s_src;
	return v;
}
static void gx2_hires_say_refused(void)
{
	if (gx2_hires_ref && !gx2_hires_ref_said) {
		gx2_hires_ref_said = 1;
		SysPrintf("[gx2gpu] %s refused (1, 2 or 4) -> 1\n", gx2_hires_ref_txt);
	}
}

static int gpu_init(void)
{
	gx2_hot_alloc();
	if (!gx2_hotp) { SysPrintf("[gx2gpu] hot block alloc FAILED (%u kB)\n", (unsigned)(sizeof(gx2_hot_t) >> 10)); return -1; }
	{ static int said; if (!said) { said = 1; SysPrintf("[gx2gpu] hot block at %p (mod 64K %u, %u kB)\n", (void *)gx2_hotp,
		(unsigned)((uintptr_t)gx2_hotp & 0xffff), (unsigned)(sizeof(gx2_hot_t) >> 10)); } }
	GX2AttribStream at[2];
	GX2Surface *sf;
	uint32_t fsize;
	int l0, l1;
	{ extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi] gpu_init\n"); }
	if (!(wcool_reacq && o_fb_reseed)) wcool_reset();
	g_vs = load_vs(0, psx_blit_gsh);
	g_ps = load_ps(0, psx_blit_gsh);
	if (!g_vs || !g_ps) {
		SysPrintf("[gx2gpu] shader load failed vs=%p ps=%p\n", g_vs, g_ps);
		return -1;
	}

	l0 = attr_loc(g_vs, "a_pos", 0);
	l1 = attr_loc(g_vs, "a_vcoord", 1);
	at[0] = (GX2AttribStream){ (uint32_t)l0, 0, 0,
		GX2_ATTRIB_FORMAT_FLOAT_32_32, GX2_ATTRIB_INDEX_PER_VERTEX, 0,
		GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_0, GX2_SQ_SEL_1),
		GX2_ENDIAN_SWAP_DEFAULT };
	at[1] = (GX2AttribStream){ (uint32_t)l1, 1, 0,
		GX2_ATTRIB_FORMAT_FLOAT_32_32, GX2_ATTRIB_INDEX_PER_VERTEX, 0,
		GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_0, GX2_SQ_SEL_1),
		GX2_ENDIAN_SWAP_DEFAULT };
	fsize = GX2CalcFetchShaderSizeEx(2, GX2_FETCH_SHADER_TESSELLATION_NONE,
		GX2_TESSELLATION_MODE_DISCRETE);
	b_fetch_prog = memalign(GX2_SHADER_PROGRAM_ALIGNMENT, fsize);
	if (!b_fetch_prog) return -1;
	GX2InitFetchShaderEx(&b_fetch, b_fetch_prog, 2, at,
		GX2_FETCH_SHADER_TESSELLATION_NONE,
		GX2_TESSELLATION_MODE_DISCRETE);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, b_fetch_prog, fsize);

	rtplace_shift();
	for (int t = 0; t < 2; t++) {
		if (g_vram[t].surface.image)
			continue;
		memset(&g_vram[t], 0, sizeof(g_vram[t]));
		sf = &g_vram[t].surface;
		sf->dim = GX2_SURFACE_DIM_TEXTURE_2D;
		sf->width = VRAM_W;
		sf->height = VRAM_H + GX2_MSK_ROWS + GX2_DSTFB_ROWS + 16;
		sf->depth = 1;
		sf->mipLevels = 1;
		sf->format = GX2_SURFACE_FORMAT_UINT_R16;
		sf->aa = GX2_AA_MODE1X;
		sf->use = GX2_SURFACE_USE_TEXTURE;
		sf->tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
		sf->swizzle = 0;
		GX2CalcSurfaceSizeAndAlignment(sf);
		sf->image = MEMAllocFromDefaultHeapEx(sf->imageSize,
			sf->alignment);
		if (!sf->image) {
			SysPrintf("[gx2gpu] vram tex alloc fail\n");
			return -1;
		}
		memset(sf->image, 0, sf->imageSize);
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			sf->image, sf->imageSize);
		GX2InitTextureRegs(&g_vram[t]);
	}
	for (int t = 0; t < 2; t++) {
		if (!g_vram[t].surface.image || g_vram_t[t].surface.image)
			continue;
		g_vram_t[t] = g_vram[t];
		gvrot_pitch[t] = (g_vram[t].surface.imageSize +
			g_vram[t].surface.alignment - 1) &
			~(g_vram[t].surface.alignment - 1);
		gvrot_base[t] = MEMAllocFromDefaultHeapEx(
			(size_t)gvrot_pitch[t] * GVROT_SLOTS,
			g_vram[t].surface.alignment);
		if (!gvrot_base[t]) {
			SysPrintf("[gx2gpu] texrot ring alloc fail "
				"(%uKB x%d sel%d)\n",
				gvrot_pitch[t] >> 10, GVROT_SLOTS, t);
			continue;
		}
		g_vram_t[t].surface.image = gvrot_base[t];
		GX2InitTextureRegs(&g_vram_t[t]);
		SysPrintf("[gx2gpu] texrot ring ok sel%d %uKB x%d\n",
			t, gvrot_pitch[t] >> 10, GVROT_SLOTS);
	}
	GX2InitSampler(&g_samp, GX2_TEX_CLAMP_MODE_CLAMP,
		GX2_TEX_XY_FILTER_MODE_POINT);

	gx2_fbquad = 1; gx2_norep = 1; gx2_nopoke = 1;
	gx2_mkwrapold = 0; gx2_nodfrinv = 0; gx2_mkbatch = 0;
	gx2_park = 0; gx2_sel0 = 0; gx2_drain = 0; gx2_mirt1 = 0;
	gx2_novovr = 0; gx2_fullinv = 0; gx2_dcflush = 0;
	gx2_aflush = 0; gx2_attrpc = 0; gx2_weinvpc = 0; gx2_texrot = 0;
	if (gx2_on_cemu < 0)
	    gx2_on_cemu = (OSGetCodegenCore() == 0);
	gx2_ovrcpu = !gx2_on_cemu;
	gx2_vmark = 1;
	gx2_bfb_mode_read();
	SysPrintf("[gx2gpu] live vmark=%d blendfb mode=%s\n", gx2_vmark, gx2_bfb_mode_name());
	gx2_rtsync_init();
	rtord_init();
	if (!vr_bounce) {
		vr_bounce = (uint8_t *)memalign(64, (size_t)VRAM_H * VRAM_W * 2);
		vr_bounce_sz = vr_bounce ? (size_t)VRAM_H * VRAM_W * 2 : 0;
	}
	if (!o_ctx) {
		o_ctx = memalign(GX2_CONTEXT_STATE_ALIGNMENT,
			sizeof(GX2ContextState));
		if (o_ctx) {
			memset(o_ctx, 0, sizeof(*o_ctx));
			GX2SetupContextStateEx(o_ctx, TRUE);
		} else SysPrintf("[gx2gpu] o_ctx alloc failed\n");
	}
	gx2_noidx = 0; gx2_nofb = 0; gx2_nofbinv = 1; zdraw_keep = 0;
	SysPrintf("[zdraw] zero-count indexed draws: skipped\n");
	{ extern const char *wiiu_cfg_get(const char *);
	  int v = gx2_hires_resolve(NULL); gx2_hires_say_refused();
	  gx2_hires = v; gx2_hshift = v >> 1;
	  if (gx2_hires_menu) { gx2_hires = gx2_hires_menu; gx2_hshift = gx2_hires >> 1; } gx2_hires_user = gx2_hires;
	  if (gx2_scale_force > 0 && gx2_scale_force < gx2_hires) {
		gx2_hires = gx2_scale_force; gx2_hshift = gx2_hires >> 1;
		SysPrintf("[gx2gpu] scale %d asked, %d by display mode\n", gx2_hires_user, gx2_hires);
	  }
	  gx2_vres = gx2_hires;
	  if (peraxis_on()) {
		int fx = gx2_force_x > 0 && gx2_force_x < gx2_hires_user ? gx2_force_x : gx2_hires_user;
		int fy = gx2_force_y > 0 && gx2_force_y < gx2_hires_user ? gx2_force_y : gx2_hires_user;
		gx2_hires = fx; gx2_hshift = fx >> 1; gx2_vres = fy;
		if (fx != gx2_hires_user || fy != gx2_hires_user)
			SysPrintf("[gx2gpu] scale %d asked, x%d wide x%d tall by display mode\n", gx2_hires_user, fx, fy);
	  }
	  if (gx2_hishot < 1) gx2_hishot = 1;
	  while (gx2_hires > 1) {
	      size_t fp = (size_t)VRAM_W * gx2_hires * (VRAM_H * gx2_vres + 1) * 13 +
			  (size_t)VRAM_W * gx2_hires * OVR_H * gx2_vres * 4 +
			  (sw_gpu_avail() ? (size_t)SW_STG_ROWS * VRAM_W * 2 : 0);
	      if (fp <= (224u << 20))
		  break;
	      SysPrintf("[gx2gpu] hires %d refused: footprint %u MB > budget %u MB -> %d\n",
			gx2_hires, (unsigned)(fp >> 20), 224u, gx2_hires >> 1);
	      gx2_hires >>= 1; gx2_hshift--;
	      if (gx2_vres > gx2_hires) gx2_vres = gx2_hires;
	  }
	  gx2_vshift = gx2_vres >> 1;
	  { gx2_rt_mem2 = GX2R_RESOURCE_USAGE_FORCE_MEM2;
	    if (gx2_hires > 1 && gx2_vres == gx2_hires)
	      SysPrintf("[gx2gpu] hires x%d (MEM2)\n", gx2_hires);
	    else if (gx2_hires > 1 || gx2_vres > 1)
	      SysPrintf("[gx2gpu] hires x%d wide x%d tall (MEM2)\n", gx2_hires, gx2_vres); } }

	if (sw_gpu_avail()) sw_stg_ready();
	{ static int anch; if (!anch) { anch = 1; rtplace_anchor(); } }
	{ extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi1] pre-stage\n"); }
	if (stage_init())
		SysPrintf("[gx2gpu] stage_init failed\n");
	{ extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi2] post-stage\n"); }
	if (gpu_init_ops()) { gz_n = 0; return -1; }
	gz_flush();
	rtplace_say();
	{ extern int wiiu_cfg_has(const char *);
	  gx2_wbfb = 1;
	  if (gx2_wbfb) SysPrintf("[gx2w] wbfb armed (blendfb=%d fb_bpp=%d)\n", gx2_blendfb, o_fb_bpp);
	  SysPrintf("[pkg] fb16=%d (fb_bpp=%d) vmark=%d blendfb=%d(%s) wbfb=%d rtsync=%s\n",
		    o_fb_bpp == 2, o_fb_bpp, gx2_vmark, gx2_blendfb, gx2_bfb_mode_name(), gx2_wbfb,
		    !gx2_rtsync ? "off" : gx2_rtsync_all ? "all" : gx2_rtsync_read ? "rtread" : "dstb"); }
	{ extern void bfbp_init_fwd(void); bfbp_init_fwd(); } { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi9] init done\n"); }
	SysPrintf("[gx2gpu] init ok: vram %ux%u pitch=%u img=%uB al=%u\n", g_vram[0].surface.width, g_vram[0].surface.height,
		g_vram[0].surface.pitch, g_vram[0].surface.imageSize, g_vram[0].surface.alignment);
	return 0;
}

static void gx2w_tr(const char *step, int a);
int wiiu_gx2gpu_seeded(void) { return o_fb_seeded; }
int wiiu_gx2gpu_ready(void)
{
	if (g_state == 0) {
		gx2w_tr("init-begin", 0);
		g_init_n++;
		g_state = gpu_init() == 0 ? 1 : -1;
		if (g_state < 0 && g_init_n == 1 && rtplace_retry_unplaced()) {
			gpu_free_set("rtplace retry");
			for (int i = 0; i < RP_N; i++) if (rt_pool[i].mem) { MEMFreeToDefaultHeap(rt_pool[i].mem); rt_pool[i].mem = NULL; rt_pool[i].cap = rt_pool[i].nd = 0; }
			g_state = gpu_init() == 0 ? 1 : -1;
		}
		gx2w_tr("init-end", g_state);
		if (g_state > 0) {
			gpu_log_rt();
			if (o_fb_reseed) {
				o_fb_reseed = 0;
				wiiu_gx2gpu_state_restored();
				SysPrintf("[gx2gpu] fbmem1 resume: o_fb reseeded\n");
			}
		} else {
			g_init_fail_n++;
			SysPrintf("[gx2gpu] INIT FAILED init=%u reacq=%u fails=%u "
				  "inuse=%uKB: GX2 renderer off until the next "
				  "resume retries\n", g_init_n, g_reacq_n,
				  g_init_fail_n, heap_inuse_kb());
			gpu_free_set("init failed");
			if (g_init_n == 1) {
				extern int gx2_r_enabled;
				gx2_r_enabled = 0;
				gx2_fellback = 1;
				SysPrintf("[gx2gpu] FALLBACK: GX2 init failed -> software renderer for this session (gx2_r_enabled=0)\n");
			}
		}
	}
	if (g_state > 0) {
		extern int gx2_raw;
		gx2_raw = 1;
	}
	return g_state > 0;
}

static uint32_t g_vram_seq;
static void we_inv(uint32_t mode, void *p, uint32_t s);
static void we_stage(void *dst, const void *src, uint32_t dstride,
		     uint32_t sstride, uint32_t len, uint32_t rows);
static void g_vram_touch(const GX2Surface *sf)
{
	uint32_t *p = (uint32_t *)
		((uint8_t *)sf->image + (sf->imageSize / 48u - 1u) * 48u);
	if (we_marshal()) {
		static uint32_t tvals[16384];
		static unsigned tn;
		uint32_t *v = &tvals[tn++ & 16383];
		*v = ++g_vram_seq;
		we_stage(p, v, 4, 4, 4, 1);
	} else
		*p = ++g_vram_seq;
	we_inv(GX2_INVALIDATE_MODE_CPU_TEXTURE, p, 4);
}
extern unsigned long long wiiu_tb_now(void);
extern unsigned long long wiiu_tb_us(unsigned long long dt);
extern unsigned long long wiiu_tb_ms(unsigned long long dt);

typedef enum {
	WE_NOP = 0,
	WE_INV, WE_DRAWE, WE_DRAWEI, WE_DRAWEII, WE_DD,
	WE_ATTR, WE_PTEX, WE_VS, WE_PS, WE_FS,
	WE_SCI, WE_CBUF, WE_VP, WE_BLEND, WE_CCTL, WE_DCTL,
	WE_ATEST, WE_PSAMP, WE_SMODE, WE_PCTL, WE_PSIZE,
	WE_STAGE,
	WE_CB,
	WE_CMASK,
	WE_GCOPY
} we_op_t;
typedef struct {
	uint32_t op;
	uint32_t av[9];
} we_ent_t;
#define WE_RING_MAX 40960
static we_ent_t we_ring[WE_RING_MAX];
static volatile int we_ring_n, we_ring_ovf;
static volatile unsigned gx2w_dlmax, gx2w_ringmax;
static OSThread *gx2w_thr;
OSThread *wiiu_gx2w_thr(void) { return gx2w_thr; }
volatile int gx2w_failed;

enum { WF_BLITRING, WF_MKWRAP, WF_FBREAD, WF_PROBE, WF_FORCED, WF_CQOVL, WF_N };
static const char *const wf_name[WF_N] = { "blitring", "mkwrap", "fbread", "probe", "forced", "cqovl" };
static volatile unsigned wf_n[WF_N], wf_last[WF_N];
static volatile unsigned wf_rep;
static unsigned wf_mkwrap_win;
static unsigned wf_mkneed_cur, wf_mkneed_max;
static int wf_mkbase = -1;
static unsigned long long wf_mkwait_ticks;
static unsigned long long wf_bail_t0; static unsigned wf_bail_k;
static void wf_set(int site)
{
	if (!gx2w_failed) {
		wf_n[site]++; wf_last[site] = wf_rep;
		unsigned long long now = wiiu_tb_now();
		if (now - wf_bail_t0 >= OSMicrosecondsToTicks(1000000ULL)) { wf_bail_t0 = now; wf_bail_k = 0; }
		if (wf_bail_k < 4) {
			wf_bail_k++;
			SysPrintf("[wfail] bail site=%s f=%u\n", wf_name[site], wf_rep);
		}
	}
	gx2w_failed = 1;
}
#define CQ_MAX 16
static int cq_n;
static short cq_r[CQ_MAX][4];
static int cq_pts;
static void cq_hit(int x0, int y0, int x1, int y1)
{
	for (int i = 0; i < cq_n; i++)
		if (x0 < cq_r[i][2] && x1 > cq_r[i][0] && y0 < cq_r[i][3] && y1 > cq_r[i][1]) {
			wf_set(WF_CQOVL);
			return;
		}
}
static void cq_add(int x0, int y0, int x1, int y1)
{
	if (cq_n >= CQ_MAX) { wf_set(WF_CQOVL); return; }
	cq_r[cq_n][0] = x0; cq_r[cq_n][1] = y0; cq_r[cq_n][2] = x1; cq_r[cq_n][3] = y1;
	cq_n++;
}

static int we_cap(void)
{
	return gx2w_thr && OSGetCurrentThread() == gx2w_thr;
}
static int gx2_modeb(void);
static volatile int we_dlrec;
static int we_marshal(void)
{
	return we_cap() && !gx2_modeb() && !we_dlrec;
}
static we_ent_t *we_ent(uint32_t op)
{
	int i = we_ring_n;
	if (i >= WE_RING_MAX) { we_ring_ovf = 1; return NULL; }
	we_ring_n = i + 1;
	we_ring[i].op = op;
	return &we_ring[i];
}
static void we_rec_inv(uint32_t m, uint32_t p, uint32_t s)
{
	we_ent_t *e = we_ent(WE_INV);
	if (e) { e->av[0] = m; e->av[1] = p; e->av[2] = s;
		 e->av[3] = weinv_ck(m, p, s); }
	if (__builtin_expect(gx2_weinvpc > 0, 0)) {
		static int done;
		if (!done) {
			done = 1;
			e = we_ent(WE_INV);
			if (e) { e->av[0] = 0x41; e->av[1] = p; e->av[2] = 0xFFFFFEE0u;
				 e->av[3] = weinv_ck(0x41, p, 0xFFFFFEE0u); }
		}
	}
}
static uint32_t we_fu(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float we_uf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static void we_stage(void *dst, const void *src, uint32_t dstride,
		     uint32_t sstride, uint32_t len, uint32_t rows)
{
	we_ent_t *e = we_ent(WE_STAGE);
	if (!e) return;
	e->av[0] = (uint32_t)dst; e->av[1] = (uint32_t)src;
	e->av[2] = dstride; e->av[3] = sstride;
	e->av[4] = len; e->av[5] = rows;
}
enum { WCB_REP_TRI = 1 };
static void fb_rep_tri(const GX2Op *op, int a, int b, int c,
		       float pgx, float pgy, int *fenced);
#define we1(o,a)           do { we_ent_t *e = we_ent(o); if (e) { \
	e->av[0]=(uint32_t)(a); } } while (0)
#define we2(o,a,b)         do { we_ent_t *e = we_ent(o); if (e) { \
	e->av[0]=(uint32_t)(a); e->av[1]=(uint32_t)(b); } } while (0)
#define we3(o,a,b,c)       do { we_ent_t *e = we_ent(o); if (e) { \
	e->av[0]=(uint32_t)(a); e->av[1]=(uint32_t)(b); \
	e->av[2]=(uint32_t)(c); } } while (0)
#define we4(o,a,b,c,d)     do { we_ent_t *e = we_ent(o); if (e) { \
	e->av[0]=(uint32_t)(a); e->av[1]=(uint32_t)(b); \
	e->av[2]=(uint32_t)(c); e->av[3]=(uint32_t)(d); } } while (0)
#define we5(o,a,b,c,d,g)   do { we_ent_t *e = we_ent(o); if (e) { \
	e->av[0]=(uint32_t)(a); e->av[1]=(uint32_t)(b); \
	e->av[2]=(uint32_t)(c); e->av[3]=(uint32_t)(d); \
	e->av[4]=(uint32_t)(g); } } while (0)
#define we6(o,a,b,c,d,g,h) do { we_ent_t *e = we_ent(o); if (e) { \
	e->av[0]=(uint32_t)(a); e->av[1]=(uint32_t)(b); \
	e->av[2]=(uint32_t)(c); e->av[3]=(uint32_t)(d); \
	e->av[4]=(uint32_t)(g); e->av[5]=(uint32_t)(h); } } while (0)

static void we_drain_ex(int dl);
static GX2Surface sw_stg;
static int gx2w_flag(void);
static void we_drain(void) { we_drain_ex(0); }
static void we_drain_ex(int dl) {
	GT_GUARD(); int n = we_ring_n;
	if ((unsigned)n > gx2w_ringmax) gx2w_ringmax = (unsigned)n;
	{ static int dl = 0;
	  if ((dl++ & 0x3f) == 0
	     ) {
		int draws = 0, cbs = 0, invs = 0, stages = 0; for (int i = 0; i < n; i++) {
			switch (we_ring[i].op) { case WE_DRAWE: case WE_DRAWEI:
			case WE_DRAWEII: draws++; break; case WE_CBUF: cbs++; break;
			case WE_INV: invs++; break; case WE_STAGE: stages++; break;
			default: break; }
		} SysPrintf("[gx2w] drain n=%d draws=%d cbuf=%d "
			"inv=%d stage=%d ovf=%d\n",
			n, draws, cbs, invs, stages, we_ring_ovf);
	  } }
	for (int i = 0; i < n; i++) {
		const we_ent_t *e = &we_ring[i];
		const uint32_t *a = e->av;
		switch (e->op) {
		case WE_INV:
			if (__builtin_expect(!weinv_ok(a[1], a[2]), 0)) {
				static int nb;
				if (nb++ < 16)
					SysPrintf("[weinv] bad dl=%d i=%d mode=%x p=%08x s=%d prev_op=%d next_op=%d ck=%d\n",
						dl, i, (unsigned)a[0], (unsigned)a[1], (int)a[2],
						i > 0 ? (int)we_ring[i - 1].op : -1,
						i + 1 < n ? (int)we_ring[i + 1].op : -1,
						a[3] == weinv_ck(a[0], a[1], a[2]));
				break;
			}
			GX2Invalidate((GX2InvalidateMode)a[0],
				(void *)a[1], a[2]); break;
		case WE_DRAWE:
			GX2DrawEx((GX2PrimitiveMode)a[0], a[1], a[2],
				a[3]); break;
		case WE_DRAWEI:
			GX2DrawIndexedEx((GX2PrimitiveMode)a[0], a[1],
				(GX2IndexType)a[2], (const void *)a[3],
				a[4], a[5]); break;
		case WE_DRAWEII:
			GX2DrawIndexedImmediateEx((GX2PrimitiveMode)a[0],
				a[1], (GX2IndexType)a[2],
				(const void *)a[3], a[4], a[5]); break;
		case WE_DD:    if (!dl) GX2DrawDone(); break;
		case WE_ATTR:
			GX2SetAttribBuffer(a[0], a[1], a[2],
				(void *)a[3]); break;
		case WE_PTEX:
			GX2SetPixelTexture((const GX2Texture *)a[0],
				a[1]); break;
		case WE_VS:
			GX2SetVertexShader((GX2VertexShader *)a[0]); break;
		case WE_PS:
			GX2SetPixelShader((GX2PixelShader *)a[0]); break;
		case WE_FS:
			GX2SetFetchShader((GX2FetchShader *)a[0]); break;
		case WE_SCI:
			GX2SetScissor(a[0], a[1], a[2], a[3]); break;
		case WE_CBUF:
			GX2SetColorBuffer((GX2ColorBuffer *)a[0],
				(GX2RenderTarget)a[1]); break;
		case WE_VP:
			GX2SetViewport(we_uf(a[0]), we_uf(a[1]),
				we_uf(a[2]), we_uf(a[3]),
				we_uf(a[4]), we_uf(a[5])); break;
		case WE_BLEND:
			GX2SetBlendControl((GX2RenderTarget)a[0],
				(GX2BlendMode)a[1],
				(GX2BlendMode)a[2],
				(GX2BlendCombineMode)a[3], a[4],
				(GX2BlendMode)a[5],
				(GX2BlendMode)a[6],
				(GX2BlendCombineMode)a[7]); break;
		case WE_CCTL:
			GX2SetColorControl((GX2LogicOp)a[0], a[1], a[2],
				a[3]); break;
		case WE_DCTL:
			GX2SetDepthOnlyControl(a[0], a[1],
				(GX2CompareFunction)a[2]); break;
		case WE_ATEST:
			GX2SetAlphaTest(a[0],
				(GX2CompareFunction)a[1],
				we_uf(a[2])); break;
		case WE_PSAMP:
			GX2SetPixelSampler((const GX2Sampler *)a[0],
				a[1]); break;
		case WE_SMODE:
			GX2SetShaderMode((GX2ShaderMode)a[0]); break;
		case WE_PCTL:
			GX2SetPolygonControl((GX2FrontFace)a[0],
				a[1], a[2], a[3],
				(GX2PolygonMode)a[4],
				(GX2PolygonMode)a[5],
				a[6], a[7], a[8]); break;
		case WE_CMASK:
			GX2SetTargetChannelMasks(
				(GX2ChannelMask)a[0], (GX2ChannelMask)a[1],
				(GX2ChannelMask)a[2], (GX2ChannelMask)a[3],
				(GX2ChannelMask)a[4], (GX2ChannelMask)a[5],
				(GX2ChannelMask)a[6], (GX2ChannelMask)a[7]);
			break;
		case WE_PSIZE:
			GX2SetPointSize(we_uf(a[0]), we_uf(a[1]));
			GX2SetPointLimits(0.0f, we_uf(a[0])); break;
		case WE_STAGE: {
			uint8_t *d = (uint8_t *)a[0];
			const uint8_t *s = (const uint8_t *)a[1];
			uint32_t dstride = a[2], sstride = a[3],
				len = a[4], rows = a[5];
			for (uint32_t r = 0; r < rows; r++)
				memmove(d + r * dstride, s + r * sstride,
					len);
			break; }
		case WE_GCOPY: {
			GX2Surface *dst = (GX2Surface *)a[0];
			GX2Rect r = { (int32_t)a[1], (int32_t)a[2], (int32_t)a[3], (int32_t)a[4] };
			GX2Point pt = { (int32_t)a[5], (int32_t)a[6] };
			for (int rep2 = 0; rep2 < 1 + stg_gcopy2x; rep2++) {
			GX2CopySurfaceEx(&sw_stg, 0, 0, dst, 0, 0, 1, &r, &pt);
			{ uint32_t row = dst->pitch * 2;
			  GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER | GX2_INVALIDATE_MODE_TEXTURE,
					(uint8_t *)dst->image + (size_t)pt.y * row, (uint32_t)(r.bottom - r.top) * row); }
			}
			if (!dl) GX2SetContextState(o_ctx ? o_ctx : NULL);
			break; }
		case WE_CB:
			switch (a[0]) {
			case WCB_REP_TRI: {
				static int cfence = 1;
				fb_rep_tri((const GX2Op *)a[1],
					a[2], a[3], a[4],
					we_uf(a[5]), we_uf(a[6]),
					&cfence);
				break; }
			default: break;
			}
			break;
		default: break;
		}
		if (!dl) wiiu_gx2_ctx_drain();
	}
	if (!dl) we_ring_n = 0;
}

static void we_inv(uint32_t mode, void *p, uint32_t s)
{
	GT_GUARD();
	if (we_marshal()) {
		we_rec_inv(mode, (uint32_t)p, s);
		return;
	}
	wiiu_gx2_ctx_drain();
	GX2Invalidate((GX2InvalidateMode)mode, p, s);
}

static int gx2_wflush = -1;
#define GX2Invalidate(m,p,s) do { if (we_marshal()) { \
		if (gx2_wflush > 0 && ((uint32_t)(m) & GX2_INVALIDATE_MODE_CPU)) DCFlushRange((void *)(p), (uint32_t)(s)); \
		we_rec_inv((uint32_t)(m),(uint32_t)(p),(uint32_t)(s)); } else { wiiu_gx2_ctx_drain(); GX2Invalidate((m),(p),(s)); } } while (0)

static volatile unsigned attrinv_refused;
static void attr_inv_bad(int line, long long x, unsigned k, uintptr_t p)
{
	static int n;
	if (x == 0) return;
	attrinv_refused++;
	if (n++ < 16)
		SysPrintf("[attrinv] refused L%d x=%lld k=%u base=%08x n=%u\n",
			line, x, k, (unsigned)p, attrinv_refused);
}
static int attr_pc_take(void)
{
	static int done;
	if (done) return 0;
	done = 1;
	return 1;
}
#define attr_flush_inv_xk(p, x, k) do { \
	uintptr_t _ai_p = (uintptr_t)(p); \
	long long _ai_x = (long long)(x); \
	unsigned _ai_k = (unsigned)(k); \
	uint32_t _ai_s; \
	if (__builtin_expect(gx2_attrpc > 0, 0) && attr_pc_take()) { \
		_ai_x = 0x1FFFFFDCll; _ai_k = 8; } \
	if (!attrinv_size(_ai_x, _ai_k, &_ai_s) || !_ai_p) { \
		attr_inv_bad(__LINE__, _ai_x, _ai_k, _ai_p); break; } \
	if (gx2_aflush > 0) { \
		uintptr_t _a = _ai_p & ~31u; \
		uintptr_t _e = (_ai_p + _ai_s + 31u) & ~31u; \
		DCFlushRange((void *)_a, (uint32_t)(_e - _a)); \
	} \
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, (void *)_ai_p, _ai_s); \
} while (0)
#define attr_flush_inv(p, s) attr_flush_inv_xk(p, s, 1)
#define OPRF_CALLW(fn, b, opwo, wek, ...) do { if (we_marshal()) { wek(opwo, __VA_ARGS__); } else { wiiu_gx2_ctx_drain(); fn(__VA_ARGS__); } } while (0)
extern uint32_t OSGetCoreId(void);
typedef struct { int rt0, rt1, m1, decl, sci_ok, cx0, cy0, cx1, cy1, gopen, gysh, rx, ry, rw, rh; float gb[4]; } v1s_shadow_t;
static v1s_shadow_t v1s_sh[3] = { { 0, 2, 2, 0 }, { 0, 2, 2, 0 }, { 0, 2, 2, 0 } };
#define v1s_rt0 (v1s_sh[OSGetCoreId() % 3].rt0)
#define v1s_rt1 (v1s_sh[OSGetCoreId() % 3].rt1)
#define v1s_m1 (v1s_sh[OSGetCoreId() % 3].m1)
#define v1s_decl (v1s_sh[OSGetCoreId() % 3].decl)
#define v1s_gopen (v1s_sh[OSGetCoreId() % 3].gopen)
static int v1s_unproven = 1;
static unsigned v1s_undecl, v1s_n[3], v1s_sw;
static unsigned v1s_sw_tot, v1s_sc_tot;
static void v1s_trip(int line)
{
	v1s_undecl++;
	if (!v1s_unproven) {
		v1s_unproven = 1;
		SysPrintf("[v1skip] GUARD: undeclared overlay draw at line %d (RT0 o_vovr %d, RT1 o_vovr %d, RT1 mask %d): map all-live, V1 groups on par until the next proven zeroing\n",
			line, v1s_rt0, v1s_rt1, v1s_m1);
	}
}
#define V1S_CTX_RESET() do { v1s_rt0 = 0; v1s_rt1 = v1s_m1 = 2; v1s_sh[OSGetCoreId() % 3].sci_ok = 0; } while (0)
static void v1s_mark_group(const v1s_shadow_t *s)
{
	if (!gx2_hotp) return;
	if (s->sci_ok) ovl_mark_op_clip(&v1s_ovm, s->gb[0], s->gb[1], s->gb[2], s->gb[3], s->gysh, s->cx0, s->cy0, s->cx1, s->cy1);
	else ovl_mark_op(&v1s_ovm, s->gb[0], s->gb[1], s->gb[2], s->gb[3], s->gysh);
}
static int v1s_sci_stale(const v1s_shadow_t *s, int x, int y, int w, int h)
{
	return gx2_v1skip > 0 && !(s->sci_ok && s->rx == x && s->ry == y && s->rw == w && s->rh == h);
}
static void v1s_sci(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
	v1s_shadow_t *s = &v1s_sh[OSGetCoreId() % 3];
	s->rx = (int)x; s->ry = (int)y; s->rw = (int)w; s->rh = (int)h;
	s->sci_ok = ovl_scissor_cells(x, y, w, h, gx2_hires, gx2_vres, &s->cx0, &s->cy0, &s->cx1, &s->cy1);
	if (s->gopen && gx2_v1skip > 0) v1s_mark_group(s);
}
static inline void v1s_cb(const GX2ColorBuffer *cb, int t)
{
	if (t == GX2_RENDER_TARGET_0) v1s_rt0 = cb == &o_vovr;
	else if (t == GX2_RENDER_TARGET_1) v1s_rt1 = cb == &o_vovr;
}
static uint64_t v1s_prof_g_tk[3];
static unsigned v1s_prof_g_n[3];
#define V1S_GUARD() do { if (gx2_v1skip > 0) { v1s_shadow_t *const _v1s = &v1s_sh[OSGetCoreId() % 3]; \
	if (gx2_v1sprof > 0) { const unsigned long long _v1g0 = wiiu_tb_now(); \
		if (_v1s->decl <= 0 && (_v1s->rt0 == 1 || (_v1s->rt1 != 0 && _v1s->m1 != 0))) v1s_trip(__LINE__); \
		v1s_prof_g_tk[OSGetCoreId() % 3] += wiiu_tb_now() - _v1g0; } \
	else if (_v1s->decl <= 0 && (_v1s->rt0 == 1 || (_v1s->rt1 != 0 && _v1s->m1 != 0))) v1s_trip(__LINE__); \
	v1s_prof_g_n[OSGetCoreId() % 3]++; } } while (0)
#define V1S_DECL_DRAW(...) do { v1s_decl++; __VA_ARGS__; v1s_decl--; } while (0)
static unsigned xk_groups, xk_bad, xk_inj;
static unsigned xk_fa_groups, xk_fa_bad, xk_fa_inj;
static void v1s_xchk(uint32_t woff, int clutP, const float uvb[4], int k, int fa)
{
	int f = 0;
	const unsigned b0 = xk_bad, i0 = xk_inj;
	xk_groups++;
	if (ovl_choose_x(&v1s_ovm, &ovr_r2m, woff, clutP, uvb, o_vyshift, 0, &f) != k) xk_bad++;
	if (gx2_v1sxinj > 0) {
		static ovl_map_t a, b;
		memcpy(&a, &v1s_ovm, sizeof a); memcpy(&b, &ovr_r2m, sizeof b); a.mir = b.mir = NULL;
		int ix0, ix1, iy0, iy1;
		ovl_fp(woff, uvb[0], uvb[1], uvb[2], uvb[3], &ix0, &ix1, &iy0, &iy1);
		if (!ovl_inj_first(&b, ix0 & 1023, iy0 & 511, ix1, iy1)) ovl_inj_first(&a, ix0 & 1023, (iy0 & 511) + o_vyshift, ix1, iy1 + o_vyshift);
		if (ovl_choose_x(&a, &b, woff, clutP, uvb, o_vyshift, 1, &f) != ovl_choose_x(&a, &b, woff, clutP, uvb, o_vyshift, 0, &f)) xk_inj++;
		if ((xk_groups & 15) == 0) { memcpy(&a, &v1s_ovm, sizeof a); a.mir = NULL; ovl_inj_first(&a, 0, 0, 1024, 512); xk_inj += (unsigned)ovl_xchk_map(&a); }
	}
	if ((xk_groups & 15) == 0) xk_bad += (unsigned)ovl_xchk_map(&v1s_ovm) + (unsigned)ovl_xchk_map(&ovr_r2m);
	if (fa) { xk_fa_groups++; xk_fa_bad += xk_bad - b0; xk_fa_inj += xk_inj - i0; }
}
static void v1s_zero(void)
{
	if (gx2_hotp) ovl_zero(&v1s_ovm);
	ovl_on_zero(&v1s_unproven, gx2_v1skip > 0 && gx2_hotp);
}
#define RTSYNC_SURF(cb) do { if ((cb).surface.image) \
	GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_COLOR_BUFFER | \
		GX2_INVALIDATE_MODE_TEXTURE), \
		(cb).surface.image, (cb).surface.imageSize); } while (0)
static int rts_issue(void) { return 1; }
#define RTSYNC_PRE() do { int _rs = 0; V1S_GUARD(); if (gx2_rtsync > 0) { \
	if ((_rs = rts_decide())) { \
	if (gx2_rtsarm > 0) _rs = rts_issue(); else { \
	RTSYNC_SURF(o_fb); RTSYNC_SURF(o_vovr); \
	if (mskp_on) RTSYNC_SURF(o_mask); } } } \
	rts_post(_rs, __LINE__); } while (0)
#define GX2DrawEx(...)                do { RTSYNC_PRE(); OPRF_CALLW(GX2DrawEx, draw, WE_DRAWE, we4, __VA_ARGS__); } while (0)
#define GX2DrawIndexedEx(...)         do { RTSYNC_PRE(); OPRF_CALLW(GX2DrawIndexedEx, draw, WE_DRAWEI, we6, __VA_ARGS__); } while (0)
#define GX2DrawIndexedImmediateEx(...) do { RTSYNC_PRE(); OPRF_CALLW(GX2DrawIndexedImmediateEx, draw, WE_DRAWEII, we6, __VA_ARGS__); } while (0)
static volatile int o_vec_hung;
volatile unsigned int wiiu_vec_pos;
#define GX2DrawDone() do { \
	if (we_marshal()) { (void)we_ent(WE_DD); } \
	else { unsigned long long _ot = wiiu_tb_now(); \
		wiiu_gx2_ctx_drain(); \
		if (o_vec_hung || wiiu_exiting) { } \
		else { GX2Flush(); uint32_t _ts = GX2GetLastSubmittedTimeStamp(); unsigned long long _d0 = _ot; \
			while (GX2GetRetiredTimeStamp() < _ts) { \
				if (wiiu_tb_ms(wiiu_tb_now() - _d0) > 4000) { o_vec_hung = 1; \
					SysPrintf("[gx2] dd-stall: retired %08x < sub %08x @%d\n", GX2GetRetiredTimeStamp(), _ts, __LINE__); break; } \
				OSSleepTicks(OSMicrosecondsToTicks(200)); } \
			if (!o_vec_hung) GX2DrawDone(); } } } while (0)
#define GX2SetAttribBuffer(...)       OPRF_CALLW(GX2SetAttribBuffer, bind, WE_ATTR, we4, __VA_ARGS__)
#define GX2SetPixelTexture(...)       OPRF_CALLW(GX2SetPixelTexture, bind, WE_PTEX, we2, __VA_ARGS__)
#define GX2SetVertexShader(...)       OPRF_CALLW(GX2SetVertexShader, bind, WE_VS, we1, __VA_ARGS__)
#define GX2SetPixelShader(...)        OPRF_CALLW(GX2SetPixelShader, bind, WE_PS, we1, __VA_ARGS__)
#define GX2SetFetchShader(...)        OPRF_CALLW(GX2SetFetchShader, bind, WE_FS, we1, __VA_ARGS__)
#define GX2SetScissor(x,y,w,h) do { \
	v1s_sci((uint32_t)(x), (uint32_t)(y), (uint32_t)(w), (uint32_t)(h)); \
	if (we_marshal()) we4(WE_SCI,(x),(y),(w),(h)); \
	else { wiiu_gx2_ctx_drain(); GX2SetScissor((x),(y),(w),(h)); } \
	} while (0)
#define GX2SetTargetChannelMasks(m0,m1,m2,m3,m4,m5,m6,m7) do { \
	if (gx2_awr > 0) awr_note(__LINE__, AWR_CM, (int)(m1), (int)(m2)); \
	v1s_m1 = (int)(m1) != 0; \
	if (we_marshal()) { we_ent_t *e = we_ent(WE_CMASK); if (e) { \
		e->av[0]=(uint32_t)(m0); e->av[1]=(uint32_t)(m1); \
		e->av[2]=(uint32_t)(m2); e->av[3]=(uint32_t)(m3); \
		e->av[4]=(uint32_t)(m4); e->av[5]=(uint32_t)(m5); \
		e->av[6]=(uint32_t)(m6); e->av[7]=(uint32_t)(m7); } } \
	else { wiiu_gx2_ctx_drain(); \
		GX2SetTargetChannelMasks((m0),(m1),(m2),(m3),(m4),(m5),(m6),(m7)); } \
	} while (0)
#define GX2SetColorBuffer(cb,t) do { \
	if (gx2_awr > 0) awr_cb(__LINE__, (cb), (int)(t)); \
	v1s_cb((cb), (int)(t)); \
	if (we_marshal()) we2(WE_CBUF,(cb),(t)); \
	else { wiiu_gx2_ctx_drain(); GX2SetColorBuffer((cb),(t)); } \
	} while (0)
#define GX2SetViewport(x,y,w,h,n,f) do { \
	if (we_marshal()) we6(WE_VP,we_fu(x),we_fu(y),we_fu(w),we_fu(h), \
			we_fu(n),we_fu(f)); \
	else { wiiu_gx2_ctx_drain(); \
		GX2SetViewport((x),(y),(w),(h),(n),(f)); } } while (0)
#define GX2SetBlendControl(t,cs,cd,cc,sa,as,ad,ac) do { \
	if (we_marshal()) { we_ent_t *e = we_ent(WE_BLEND); if (e) { \
		e->av[0]=(uint32_t)(t); e->av[1]=(uint32_t)(cs); \
		e->av[2]=(uint32_t)(cd); e->av[3]=(uint32_t)(cc); \
		e->av[4]=(uint32_t)(sa); e->av[5]=(uint32_t)(as); \
		e->av[6]=(uint32_t)(ad); e->av[7]=(uint32_t)(ac); } } \
	else { wiiu_gx2_ctx_drain(); \
		GX2SetBlendControl((t),(cs),(cd),(cc),(sa),(as),(ad),(ac)); } \
	} while (0)
#define GX2SetColorControl(lo,m,mw,cw) do { \
	if (we_marshal()) we4(WE_CCTL,(lo),(m),(mw),(cw)); \
	else { wiiu_gx2_ctx_drain(); \
		GX2SetColorControl((lo),(m),(mw),(cw)); } } while (0)
#define GX2SetDepthOnlyControl(dt,dw,cf) do { \
	if (we_marshal()) we3(WE_DCTL,(dt),(dw),(cf)); \
	else { wiiu_gx2_ctx_drain(); \
		GX2SetDepthOnlyControl((dt),(dw),(cf)); } } while (0)
#define GX2SetAlphaTest(at,cf,ref) do { \
	if (we_marshal()) we3(WE_ATEST,(at),(cf),we_fu(ref)); \
	else { wiiu_gx2_ctx_drain(); \
		GX2SetAlphaTest((at),(cf),(ref)); } } while (0)
#define GX2SetPixelSampler(s,u) do { \
	if (we_marshal()) we2(WE_PSAMP,(s),(u)); \
	else { wiiu_gx2_ctx_drain(); GX2SetPixelSampler((s),(u)); } \
	} while (0)
#define GX2SetShaderMode(m) do { \
	if (we_marshal()) we1(WE_SMODE,(m)); \
	else { wiiu_gx2_ctx_drain(); GX2SetShaderMode((m)); } \
	} while (0)
#define GX2SetPolygonControl(ff,cf,cb,em,mf,mb,of,ob,op) do { \
	if (we_marshal()) { we_ent_t *e = we_ent(WE_PCTL); if (e) { \
		e->av[0]=(uint32_t)(ff); e->av[1]=(uint32_t)(cf); \
		e->av[2]=(uint32_t)(cb); e->av[3]=(uint32_t)(em); \
		e->av[4]=(uint32_t)(mf); e->av[5]=(uint32_t)(mb); \
		e->av[6]=(uint32_t)(of); e->av[7]=(uint32_t)(ob); \
		e->av[8]=(uint32_t)(op); } } \
	else { wiiu_gx2_ctx_drain(); \
		GX2SetPolygonControl((ff),(cf),(cb),(em),(mf),(mb), \
			(of),(ob),(op)); } } while (0)
#define GX2SetPointSize(x,y) do { \
	if (we_marshal()) we2(WE_PSIZE,we_fu(x),we_fu(y)); \
	else { wiiu_gx2_ctx_drain(); GX2SetPointSize((x),(y)); \
		GX2SetPointLimits(0.0f, (x)); } \
	} while (0)
static int ovr_kl_n;
static void bmp_or(uint32_t *bmp, int wpr, int x0, int y0,
		   int x1, int y1);
static void bmp_andn(uint32_t *bmp, int wpr, int x0, int y0,
		     int x1, int y1);
static int  bmp_any(const uint32_t *bmp, int wpr, int x0, int y0,
		    int x1, int y1);
static int fbq_fired, fbq_skipped;
static unsigned long long fbq_us;
static void vovr_fresh_clr(int x0, int y0, int x1, int y1)
{
	if (x0 < 0) x0 = 0;
	if (x1 > VRAM_W) x1 = VRAM_W;
	if (y0 < 0) y0 = 0;
	if (y1 > VRAM_H) y1 = VRAM_H;
	bmp_andn(vovr_fresh, VRAM_W / 32, x0, y0, x1, y1);
}
static int fbq_needed(int x0, int y0, int x1, int y1)
{
	if (x0 < 0) x0 = 0;
	if (x1 > VRAM_W) x1 = VRAM_W;
	if (y0 < 0) y0 = 0;
	if (y1 > VRAM_H) y1 = VRAM_H;
	if (x1 <= x0 || y1 <= y0) return 0;
	const int wpr = VRAM_W / 32;
	int wx0 = x0 >> 5, wx1 = (x1 - 1) >> 5;
	uint32_t lo = ~0u << (x0 & 31);
	uint32_t hi = ~0u >> (31 - ((x1 - 1) & 31));
	for (int y = y0; y < y1; y++) {
		const uint32_t *ur = fb_unsynced + y * wpr;
		const uint32_t *fr = vovr_fresh + y * wpr;
		for (int w = wx0; w <= wx1; w++) {
			uint32_t m = ~0u;
			if (w == wx0) m &= lo;
			if (w == wx1) m &= hi;
			if (ur[w] & ~fr[w] & m)
				return 1;
		}
	}
	return 0;
}
static void bmp_or(uint32_t *bmp, int wpr, int x0, int y0,
		   int x1, int y1)
{
	if (x1 <= x0 || y1 <= y0) return;
	int wx0 = x0 >> 5, wx1 = (x1 - 1) >> 5;
	uint32_t lo = ~0u << (x0 & 31);
	uint32_t hi = ~0u >> (31 - ((x1 - 1) & 31));
	for (int y = y0; y < y1; y++) {
		uint32_t *row = bmp + (size_t)y * wpr;
		if (wx0 == wx1) { row[wx0] |= lo & hi; continue; }
		row[wx0] |= lo;
		for (int w = wx0 + 1; w < wx1; w++) row[w] = ~0u;
		row[wx1] |= hi;
	}
}
static void bmp_andn(uint32_t *bmp, int wpr, int x0, int y0,
		     int x1, int y1)
{
	if (x1 <= x0 || y1 <= y0) return;
	int wx0 = x0 >> 5, wx1 = (x1 - 1) >> 5;
	uint32_t lo = ~0u << (x0 & 31);
	uint32_t hi = ~0u >> (31 - ((x1 - 1) & 31));
	for (int y = y0; y < y1; y++) {
		uint32_t *row = bmp + (size_t)y * wpr;
		if (wx0 == wx1) { row[wx0] &= ~(lo & hi); continue; }
		row[wx0] &= ~lo;
		for (int w = wx0 + 1; w < wx1; w++) row[w] = 0;
		row[wx1] &= ~hi;
	}
}
static int bmp_any(const uint32_t *bmp, int wpr, int x0, int y0,
		   int x1, int y1)
{
	if (x1 <= x0 || y1 <= y0) return 0;
	int wx0 = x0 >> 5, wx1 = (x1 - 1) >> 5;
	uint32_t lo = ~0u << (x0 & 31);
	uint32_t hi = ~0u >> (31 - ((x1 - 1) & 31));
	for (int y = y0; y < y1; y++) {
		const uint32_t *row = bmp + (size_t)y * wpr;
		if (wx0 == wx1) {
			if (row[wx0] & lo & hi) return 1;
			continue;
		}
		if (row[wx0] & lo) return 1;
		for (int w = wx0 + 1; w < wx1; w++)
			if (row[w]) return 1;
		if (row[wx1] & hi) return 1;
	}
	return 0;
}
static void fb_unsynced_set(int x0, int y0, int x1, int y1)
{
	if (x0 < 0) x0 = 0;
	if (x1 > VRAM_W) x1 = VRAM_W;
	if (y0 < 0) y0 = 0;
	if (y1 > VRAM_H) y1 = VRAM_H;
	bmp_or(fb_unsynced, VRAM_W / 32, x0, y0, x1, y1);
	bmp_andn(vovr_fresh, VRAM_W / 32, x0, y0, x1, y1);
}
static void fb_unsynced_clr(int x0, int y0, int x1, int y1)
{
	bmp_andn(fb_unsynced, VRAM_W / 32, x0, y0, x1, y1);
}
static int fb_unsynced_any(int x0, int y0, int x1, int y1)
{
	return bmp_any(fb_unsynced, VRAM_W / 32, x0, y0, x1, y1);
}
static void mf_dirty(int x0, int y0, int x1, int y1)
{
	if (x0 < 0) x0 = 0;
	if (x1 > VRAM_W) x1 = VRAM_W;
	if (y0 < 0) y0 = 0;
	if (y1 > VRAM_H) y1 = VRAM_H;
	bmp_andn(fb_mfresh, VRAM_W / 32, x0, y0, x1, y1);
}
static int mf_stale(int x0, int y0, int x1, int y1)
{
	if (x1 <= x0 || y1 <= y0) return 0;
	int wx0 = x0 >> 5, wx1 = (x1 - 1) >> 5;
	uint32_t lo = ~0u << (x0 & 31);
	uint32_t hi = ~0u >> (31 - ((x1 - 1) & 31));
	for (int y = y0; y < y1; y++) {
		const uint32_t *row = fb_mfresh + (size_t)y * (VRAM_W / 32);
		if (wx0 == wx1) {
			if (~row[wx0] & lo & hi) return 1;
			continue;
		}
		if (~row[wx0] & lo) return 1;
		for (int w = wx0 + 1; w < wx1; w++)
			if (~row[w]) return 1;
		if (~row[wx1] & hi) return 1;
	}
	return 0;
}
static void mf_fresh(int x0, int y0, int x1, int y1)
{
	bmp_or(fb_mfresh, VRAM_W / 32, x0, y0, x1, y1);
}
static const GX2Op   *rep_ops;
static int            rep_nops, rep_ncov, rep_cpy_len, rep_msk_len;
static int            rep_nv, rep_ni, rep_ndrop;
static const uint16_t *rep_cov, *rep_snap, *rep_msk;
static float         *rep_xy, *rep_uv, *rep_qd, *rep_qs;
static GX2VertColor  *rep_col;
static uint16_t      *rep_idx;
static int            rep_sel;
GX2ContextState *wiiu_gx2gpu_ctx(void) { return o_ctx; }
static const uint16_t *rep_vram;
static uint16_t       dr_snap[VRAM_W * VRAM_H] __attribute__((aligned(64)));
static uint16_t       dr_snap2[VRAM_W * VRAM_H] __attribute__((aligned(64)));
#define DR_SNAP_ANY(p) ((p) == dr_snap || (p) == dr_snap2)

static void al_op(const rts_op_t *ro) { (void)ro; }
static void al_post(void) { }

static void uvdir_flags(const GX2Op *op, float *prm, int stride, int vend)
{
	const uint16_t *ix = rep_idx + op->iofs;
	for (int t = 0; t + 2 < op->icount; t += 3) {
		int a = ix[t], b = ix[t + 1], c = ix[t + 2];
		if (a < op->v0 || b < op->v0 || c < op->v0 ||
		    a >= vend || b >= vend || c >= vend) continue;
		const float *pa = rep_xy + a * 2, *pb = rep_xy + b * 2,
		            *pc = rep_xy + c * 2;
		const float *ua = rep_uv + a * 2, *ub = rep_uv + b * 2,
		            *uc = rep_uv + c * 2;
		float x1 = pb[0] - pa[0], y1 = pb[1] - pa[1];
		float x2 = pc[0] - pa[0], y2 = pc[1] - pa[1];
		float det = x1 * y2 - x2 * y1;
		if (det == 0.0f) continue;
		float u1 = ub[0] - ua[0], u2 = uc[0] - ua[0];
		float v1 = ub[1] - ua[1], v2 = uc[1] - ua[1];
		const float k = 256.0f / det;
		float dudx = (u1 * y2 - u2 * y1) * k, dudy = (x1 * u2 - x2 * u1) * k;
		float dvdx = (v1 * y2 - v2 * y1) * k, dvdy = (x1 * v2 - x2 * v1) * k;
		if (fabsf(fabsf(dudx) - 1.0f) >= 0.01f ||
		    fabsf(fabsf(dvdy) - 1.0f) >= 0.01f ||
		    fabsf(dudy) >= 0.01f || fabsf(dvdx) >= 0.01f)
			continue;
		uint32_t bits = (dudx < 0.0f ? 4096u : 0u) |
		                (dvdy < 0.0f ? 8192u : 0u);
		if (!bits) continue;
		const int vv[3] = {a, b, c};
		for (int q = 0; q < 3; q++) {
			float *p = prm + vv[q] * stride;
			p[9] = (float)((uint32_t)p[9] | bits);
		}
	}
}

#define PRM_ROT_SLOTS 32
#define PRM_ROT_VERTS 128
static unsigned gx2_prm_rot;
#define PRMB(a, n) ((a)[rep_sel] + gx2_prm_rot * (n))
#define PRMSZ(a, n) (sizeof((a)[0]) - gx2_prm_rot * (n) * sizeof(float))
static void rep_begin(void)
{
	extern unsigned short *psxVuw;
	vs_sub[gx2_vsel % 3] = vs_rg[gx2_vsel % 3];
	rep_ops = gx2_ops; rep_nops = gx2_nops;
	rep_cov = gx2_cov; rep_ncov = gx2_ncov;
	rep_snap = gx2_cpy_snap; rep_cpy_len = gx2_cpy_len;
	rep_msk = gx2_msk_bits; rep_msk_len = gx2_msk_len;
	rep_xy = gx2_xy; rep_col = gx2_col; rep_uv = gx2_uv;
	rep_idx = gx2_idx; rep_qd = gx2_qd; rep_qs = gx2_qs;
	rep_nv = gx2_nv; rep_ni = gx2_ni; rep_ndrop = gx2_ndrop;
	rep_sel = gx2_sel0 > 0 ? 0 : gx2_bufsel;
	{ extern int gx2_bfb_rec; rep_bfb = gx2_bfb_rec && gx2_blendfb > 0; }
	rep_vram = (const uint16_t *)psxVuw;
	gvrot_pending = 1;
}
void wiiu_gx2gpu_upload_vram(const uint16_t *vram)
{
	GT_GUARD();
	rep_begin();
	unsigned long long t0 = wiiu_tb_now();
	GX2Surface *sf = &g_vram[rep_sel].surface;
	const uint8_t *s = (const uint8_t *)vram;
	uint32_t drow = sf->pitch * 2;
	uint8_t *d = (uint8_t *)sf->image;
	for (int y = 0; y < VRAM_H; y++) {
		memcpy(d, s, VRAM_W * 2);
		d += drow; s += VRAM_W * 2;
	}
	memset(fb_stpmap, 0xff, sizeof(fb_stpmap));
	memset(fb_mfresh, 0, sizeof(fb_mfresh));
	DCFlushRange(sf->image, (size_t)VRAM_H * drow);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
		sf->image, sf->imageSize);
	memset(gv_dirty[rep_sel], 0, sizeof gv_dirty[0]);
	gv_foreign_reset(rep_sel);
	memset(wro_x1[rep_sel], 0, sizeof wro_x1[0]);
	memset(mid_dirty[rep_sel], 0, sizeof mid_dirty[0]);
	dr_sync_pending = 0;
	memcpy(vram_prev, vram, sizeof(vram_prev));
	vram_prev_valid = 1;
	g_vram_touch(sf);
	ovr_clear();
	wiiu_gx2_ctx_drain();
	uint64_t _uf = wiiu_tb_us(wiiu_tb_now() - t0);
	wiiu_gx2vram_us += _uf;
	wiiu_gx2up_full_us += _uf;
}

static void gx2_dr_sync(void);
unsigned long long wiiu_gx2dr_rows, wiiu_gx2dr_kb, wiiu_gx2dr_cp,
		   wiiu_gx2dr_mid, wiiu_gx2dr_fr, wiiu_gx2dr_mrg,
		   wiiu_gx2dr_frkb, wiiu_gx2st_dmae, wiiu_gx2st_cpu;
unsigned long long wiiu_gx2dr_cmp, wiiu_gx2dr_cpy, wiiu_gx2dr_pre,
	wiiu_gx2dr_tot, wiiu_gx2dr_scan, wiiu_gx2dr_hash, wiiu_gx2dr_mm;

static void upload_frame_body(const uint16_t *vram,
			      int sx, int sy, int w, int h);
static int gx2w_orphan_busy(void);
void wiiu_gx2gpu_upload_vram_frame(const uint16_t *vram,
				   int sx, int sy, int w, int h)
{
	if (gx2w_orphan_busy()) return;
	gx2_set_wait(gx2_bufsel);
	rep_begin();
	upload_frame_body(vram, sx, sy, w, h);
}
static void upload_frame_body(const uint16_t *vram,
			      int sx, int sy, int w, int h)
{
	unsigned long long t0 = wiiu_tb_now();
	if (dr_sync_pending) {
		if (DR_SNAP_ANY(pend_vram) && DR_SNAP_ANY(vram)) pend_vram = vram;
		pend_seed = 1;
		gx2_dr_sync();
	}

	int fx0 = VRAM_W, fy0 = VRAM_H, fx1 = 0, fy1 = 0;
	if (w > 0 && h > 0) {
		fx0 = sx; fy0 = sy; fx1 = sx + w; fy1 = sy + h;
	}
	for (int i = 0; i < rep_nops; i++) {
		const GX2Op *op = &rep_ops[i];
		if (op->kind != 0 || op->cw <= 0 || op->ch <= 0)
			continue;
		if (op->dx < fx0) fx0 = op->dx;
		if (op->dy < fy0) fy0 = op->dy;
		if (op->dx + op->cw > fx1) fx1 = op->dx + op->cw;
		if (op->dy + op->ch > fy1) fy1 = op->dy + op->ch;
	}
	if (fx0 < 0) fx0 = 0;
	if (fy0 < 0) fy0 = 0;
	if (fx1 > VRAM_W) fx1 = VRAM_W;
	if (fy1 > VRAM_H) fy1 = VRAM_H;
	if (rep_nops > 0) {
		pend_vram = vram;
		pend_fx0 = fx0; pend_fy0 = fy0;
		pend_fx1 = fx1; pend_fy1 = fy1;
		pend_buf = rep_sel;
		if (!vram_prev_valid) {
			vram_prev_valid = 1;
			pend_seed = 1;
		}
		dr_sync_pending = 1;
	}
	memset(fb_stpmap, 0xff, sizeof(fb_stpmap));
	memset(fb_mfresh, 0, sizeof(fb_mfresh));
	g_vram_touch(&g_vram[rep_sel].surface);
	wiiu_gx2_ctx_drain();
	uint64_t _ub = wiiu_tb_us(wiiu_tb_now() - t0);
	wiiu_gx2vram_us += _ub;
	wiiu_gx2up_body_us += _ub;
}
void wiiu_gx2gpu_upload_vram_reset(void) { vram_prev_valid = 0; }

static void vec_seed_gvram(void);
static void vec_cold_surf(GX2Surface *sf);
static int gpuclr_cpu(void)
{
	static int v = -1;
	if (v < 0) { v = 0; SysPrintf("[gx2gpu] target clears: GPU\n"); }
	return v;
}
static GX2ColorBuffer *gz_pend[8];
static void gz_zero(GX2ColorBuffer *cb, GX2Texture *t)
{
	if (gx2_awr > 0 && (cb == &o_vovr || cb == &o_mask)) awr_note(__LINE__, AWR_W, cb == &o_vovr ? 1 : 2, 0);
	if (gpuclr_cpu() || gz_n >= 8) { memset(t->surface.image, 0, t->surface.imageSize); return; }
	gz_pend[gz_n++] = cb;
}
static void gz_flush(void)
{
	if (!gz_n) return;
	extern unsigned long long wiiu_tb_now(void); extern unsigned long long wiiu_tb_ms(unsigned long long);
	unsigned long long t0 = wiiu_tb_now(), b = 0;
	for (int i = 0; i < gz_n; i++) { GX2ClearColor(gz_pend[i], 0.0f, 0.0f, 0.0f, 0.0f); b += gz_pend[i]->surface.imageSize; }
	V1S_CTX_RESET();
	GX2SetContextState(o_ctx ? o_ctx : NULL);
	GX2DrawDone();
	for (int i = 0; i < gz_n; i++) DCInvalidateRange(gz_pend[i]->surface.image, gz_pend[i]->surface.imageSize);
	SysPrintf("[gx2gpu] init clears on the GPU: %d targets, %llu MB, %llu ms\n", gz_n, b >> 20, wiiu_tb_ms(wiiu_tb_now() - t0));
	gz_n = 0;
}
static void cold_clear_gpu(void)
{
	GX2ColorBuffer *cbs[4] = { &o_fb, &o_mirror, &o_vovr, &o_stage };
	for (int i = 0; i < 4; i++)
		if (cbs[i]->surface.image) {
			if (gx2_awr > 0 && cbs[i] == &o_vovr) awr_note(__LINE__, AWR_W, 3, 0);
			GX2ClearColor(cbs[i], 0.0f, 0.0f, 0.0f, 0.0f);
		}
	V1S_CTX_RESET();
	GX2SetContextState(o_ctx ? o_ctx : NULL);
	GX2DrawDone();
	for (int i = 0; i < 4; i++)
		if (cbs[i]->surface.image) DCInvalidateRange(cbs[i]->surface.image, cbs[i]->surface.imageSize);
}
void wiiu_gx2gpu_upload_burst(int w, int h)
{
	static int off = -1;
	if (w * h < 64 * 64) return;
	if (off < 0) off = 0;
	if (off) return;
	s_upl_seq++;
}

void wiiu_gx2gpu_state_restored(void)
{
	GT_GUARD();
	extern unsigned char *psxVub;
	extern void gx2_vwr_reset(const uint16_t *);
	extern int gx2_r_enabled;
	if (gx2_r_enabled != 1) return;
	{ extern int wiiu_gx2w_pending(void);
	  extern void wiiu_gx2w_drain(void);
	  if (wiiu_gx2w_pending()) wiiu_gx2w_drain(); }
	rts_hook(RTH_RESTORED);
	rtgate_reset();
	wcool_reset();
	memcpy(vram_sync, psxVub, sizeof(vram_sync));
	memset(po_bits, 0, sizeof(po_bits));
	gx2_vwr_reset((const uint16_t *)psxVub);
	memcpy(vram_prev, psxVub, sizeof(vram_prev));
	vram_prev_valid = 1;
	dr_sync_state_reset();
	GX2DrawDone();
	for (int t = 0; t < 2; t++) {
		GX2Surface *sf = &g_vram[t].surface;
		if (!sf->image || !gvrot_base[t]) continue;
		sf->image = (uint8_t *)gvrot_base[t] +
			(size_t)(gvrot_seq++ % GVROT_SLOTS) * gvrot_pitch[t];
		GX2InitTextureRegs(&g_vram[t]);
	}
	vec_seed_gvram();
	memset(gv_dirty, 0, sizeof gv_dirty);
	memset(vovr_fresh, 0, sizeof vovr_fresh);
	{ extern unsigned long long wiiu_tb_now(void); extern unsigned long long wiiu_tb_ms(unsigned long long);
	  unsigned long long _t = wiiu_tb_now();
	  if (gpuclr_cpu()) {
		vec_cold_surf(&o_fb.surface);
		vec_cold_surf(&o_mirror.surface);
		vec_cold_surf(&o_vovr.surface);
		vec_cold_surf(&o_stage.surface);
	  } else {
		cold_clear_gpu();
	  }
	  SysPrintf("[gx2gpu] reseed cold pass %llu ms\n", wiiu_tb_ms(wiiu_tb_now() - _t)); }
	ovl_zero(&ovr_r2m);
	v1s_zero();
	ovr_kl_n = 0;
	memset(fb_stpmap, 0xff, sizeof(fb_stpmap));
	memset(fb_mfresh, 0, sizeof(fb_mfresh));
	memset(fb_unsynced, 0, sizeof(fb_unsynced));
	memset(fb_sampmap, 0, sizeof(fb_sampmap));
	memset(dr_tight, 0, sizeof(dr_tight));
	memset(dt_stale, 0, sizeof(dt_stale));
	dt_stale_any[0] = dt_stale_any[1] = 0;
	dt_stale_nb[0] = dt_stale_nb[1] = 0;
	memset(s_ph, 0, sizeof s_ph);
	memset(s_tt, 0, sizeof s_tt);
	memset(s_lrun, 0, sizeof s_lrun);
	dr_tight_valid = dr_tight_fresh = 0;
	{ extern void gx2_frame_reset(void); gx2_frame_reset(); }
	o_ovr_n = 0;
	o_fb_seeded = 0;
	o_fb_need_sync = 0;
	SysPrintf("[gx2] state_restored: banks reseeded, o_fb reseed armed\n");
}

static int gx2_intpres = -1;
void wiiu_gx2gpu_set_intpres(int on) { gx2_intpres = !!on; }
int wiiu_gx2gpu_get_intpres(void)
{
	if (gx2_intpres < 0) { extern int wiiu_cfg_has(const char *); gx2_intpres = wiiu_cfg_has("gx2intpres"); }
	return gx2_intpres;
}
static void v1s_audit(void);
void wiiu_gx2gpu_present(GX2ColorBuffer *cbuf, int sx, int sy, int w, int h,
	float disp_ar)
{
	float cw, ch, vpw, vph, vpx, vpy;
	gx2w_tr("present", w);

	{
		static int s_ent;
		if ((s_ent++ & 0x3f) == 0)
			SysPrintf("[fl] present enter cb=%p p_ps=%p fbimg=%p\n",
				(void *)cbuf, (void *)p_ps,
				(void *)o_fb.surface.image);
	}
	if (!cbuf || !p_ps) return;
	v1s_audit();
	{ extern int wiiu_vec_sweep_active(void);
	  extern int wiiu_gx2w_pending(void);
	  int vec_own = wiiu_vec_sweep_active() || wiiu_gx2w_pending();
	if (!vec_own && !o_fb_seeded) {
		GX2SetColorBuffer(&o_fb, GX2_RENDER_TARGET_0);
		GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires, VRAM_H * gx2_vres,
		0.0f, 1.0f);
		marker_sync_rect(0, 0, VRAM_W, VRAM_H, 1, NULL, 0, NULL);
		o_fb_seeded = 1;
	} else if (o_fb_need_sync && !vec_own) {
		GX2SetColorBuffer(&o_fb, GX2_RENDER_TARGET_0);
		GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires, VRAM_H * gx2_vres,
		0.0f, 1.0f);
		marker_sync_rect(0, 0, VRAM_W, VRAM_H, 0, NULL, 0, NULL);
		o_fb_need_sync = 0;
	}
	  }
	cw = (float)cbuf->surface.width;
	ch = (float)cbuf->surface.height;
	{
		float ta = disp_ar;
		if (ta > cw / ch) {
			vpw = cw; vph = cw / ta;
			vpx = 0; vpy = (ch - vph) / 2.0f;
		} else {
			vph = ch; vpw = ch * ta;
			vpy = 0; vpx = (cw - vpw) / 2.0f;
		}
		if (fabsf(ta - 4.0f / 3.0f) < 0.001f && wiiu_gx2gpu_get_intpres()) {
			static int s_k, s_sh;
			int sh = h * gx2_vres, k = sh > 0 ? (int)ch / sh : 0;
			if (k >= 1 && (float)(k * sh) < vph) {
				vph = (float)(k * sh); vpw = vph * ta;
				if (vpw > cw) vpw = cw;
				vpx = floorf((cw - vpw) / 2.0f); vpy = floorf((ch - vph) / 2.0f);
			}
			if (k != s_k || sh != s_sh) {
				s_k = k; s_sh = sh;
				SysPrintf("[gx2gpu] integer present: %d source lines x%d -> %.0f of %.0f lines\n", sh, k, vph, ch);
			}
		}
	}
	mskp_rt(0);
	GX2SetColorBuffer(cbuf, GX2_RENDER_TARGET_0);
	GX2SetViewport(0.0f, 0.0f, cw, ch, 0.0f, 1.0f);
	GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_COLOR_BUFFER | GX2_INVALIDATE_MODE_TEXTURE),
		o_fb.surface.image, o_fb.surface.imageSize);
	{
		static int s_pdbg;
		if ((s_pdbg++ & 0x3f) == 0) {
			extern int gx2_nops, gx2_r_enabled, gx2_st_polys;
			SysPrintf("[fl] present cb=%p p_ps=%p fb %ux%u crop=%d,%d %dx%d ren=%d nops=%d polys=%d\n", (void *)cbuf, (void *)p_ps, o_fb.surface.width, o_fb.surface.height, sx, sy, w, h, gx2_r_enabled, gx2_nops, gx2_st_polys);
		}
	}
	{
		static int s_pres2 = -1;
		if (s_pres2 < 0) {
			FILE *pf = fopen(
				WS_SD_ROOT "/gx2oldpres", "r");
			s_pres2 = pf ? 0 : 1;
			if (pf) fclose(pf);
		}
	if (
	    0
	    ) {
	} else if (s_pres2) {
		extern int wiiu_gx2fb_flip_cb(GX2ColorBuffer *wcb,
			GX2Texture *tex, float sx, float sy,
			float sw, float sh,
			float drx, float dry, float drw, float drh);
		wiiu_gx2fb_flip_cb(cbuf, &o_fbt,
			(float)(sx * gx2_hires), (float)(sy * gx2_vres),
			(float)(w * gx2_hires), (float)(h * gx2_vres),
			vpx, vpy, vpw, vph);
	} else {
			blit_tex_quad(cbuf, &o_fbt, p_ps,
				vpx, vpy, vpx + vpw, vpy + vph, sx, sy, w, h);
		}
	}
	if (gx2_dlts > 0) {
		unsigned k = (presg_k + 1) & 7;
		presg[k] = 0; DCFlushRange(&presg[k], 8);
		GX2SampleBottomGPUCycle(&presg[k]);
		presg_k = k;
	}
}

static GX2VertexShader *o_vs;

static GX2FetchShader o_fetch;
static void *o_fetch_prog;
static int o_mk_set = -1, o_mk_v, o_mk_i, o_mk_dropped;
int o_mk_blits;
static int o_ndraws;
static float o_prm[2][GX2_MAX_VERTS * 50 + PRM_ROT_SLOTS * PRM_ROT_VERTS * 50];
static float o_prm2[2][GX2_MAX_VERTS * 50 + PRM_ROT_SLOTS * PRM_ROT_VERTS * 50] __attribute__((aligned(64)));
static float o_sprm[2][GX2_MAX_VERTS * 12 + 64 + PRM_ROT_SLOTS * PRM_ROT_VERTS * 12] __attribute__((aligned(64)));
static uint32_t o_slim_v[GX2_MAX_VERTS / 32];
static float m_prm[2][GX2_MK_END * 12 + 64 + PRM_ROT_SLOTS * PRM_ROT_VERTS * 12] __attribute__((aligned(64)));
static float o_uvb[GX2_MAX_OPS][4];
static void gx2gpu_free_ops_set(void)
{
	vs_free(&o_vs);
	ps_free(&o_ps);
	ps_free(&o_psf);
	ps_free(&o_psfn);
	ps_free(&o_psv1);
	ps_free(&o_psv1sv); ps_free(&o_psv1sn);
	ps_free(&o_psv1b); ps_free(&o_psv1t); ps_free(&o_psv1bt);
	ps_free(&o_psv1e);
	ps_free(&o_psv0m);
	ps_free(&o_psu0); ps_free(&o_psv0mh);
	ps_free(&o_psv1fa);
	ps_free(&o_psv1fasv); ps_free(&o_psv1fasn);
	ps_free(&o_psv1fab); ps_free(&o_psv1fabsv); ps_free(&o_psv1fabsn);
	for (int b = 0; b < 2; b++) for (int i = 0; i < 3; i++) ps_free(&o_psv1fx[b][i]);
	ps_free(&o_psk1);
	if (o_fetch_prog) { free(o_fetch_prog); o_fetch_prog = NULL; }
}

static int fb16_field(unsigned m, int width)
{
	if (!m) return -1;
	int sh = 0; while (!((m >> sh) & 1u)) sh++;
	return (m >> sh) == ((1u << width) - 1u) ? sh : -1;
}
static int fb16_calibrate(void)
{
	GX2Texture t; GX2ColorBuffer cb;
	memset(&t, 0, sizeof t); memset(&cb, 0, sizeof cb);
	t.surface.width = 64; t.surface.height = 8; t.surface.depth = 1; t.surface.mipLevels = 1;
	t.surface.format = GX2_SURFACE_FORMAT_UNORM_R5_G5_B5_A1; t.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
	t.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
	t.surface.use = GX2_SURFACE_USE_TEXTURE | GX2_SURFACE_USE_COLOR_BUFFER;
	GX2CalcSurfaceSizeAndAlignment(&t.surface);
	cb.surface = t.surface; cb.viewNumSlices = 1;
	if (!GX2RCreateSurface(&t.surface, GX2R_RESOURCE_BIND_TEXTURE | GX2R_RESOURCE_BIND_COLOR_BUFFER |
		GX2R_RESOURCE_USAGE_CPU_READ | GX2R_RESOURCE_USAGE_CPU_WRITE | GX2R_RESOURCE_USAGE_GPU_WRITE |
		GX2R_RESOURCE_USAGE_GPU_READ | GX2R_RESOURCE_USAGE_FORCE_MEM2)) return 0;
	cb.surface = t.surface;
	GX2InitColorBufferRegs(&cb);
	unsigned m[3];
	const float c[3][4] = { {1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0} };
	for (int i = 0; i < 3; i++) {
		GX2ClearColor(&cb, c[i][0], c[i][1], c[i][2], c[i][3]);
		GX2DrawDone();
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU, t.surface.image, t.surface.imageSize);
		const uint8_t *p = (const uint8_t *)t.surface.image;
		m[i] = (unsigned)p[0] << 8 | p[1];
	}
	GX2RDestroySurfaceEx(&t.surface, 0);
	V1S_CTX_RESET();
	GX2SetContextState(o_ctx ? o_ctx : NULL);
	for (int be = 1; be >= 0; be--) {
		unsigned r = be ? m[0] : ((m[0] & 255u) << 8 | m[0] >> 8);
		unsigned g = be ? m[1] : ((m[1] & 255u) << 8 | m[1] >> 8);
		unsigned b = be ? m[2] : ((m[2] & 255u) << 8 | m[2] >> 8);
		int sr = fb16_field(r, 5), sg = fb16_field(g, 5), sb = fb16_field(b, 5);
		if (sr >= 0 && sg >= 0 && sb >= 0 && !(r & g) && !(r & b) && !(g & b)) {
			fb16_be = be; fb16_sr = sr; fb16_sg = sg; fb16_sb = sb;
			SysPrintf("[gx2gpu] fb16 layout: %s r<<%d g<<%d b<<%d (masks %04x %04x %04x)\n",
				  be ? "BE" : "LE", sr, sg, sb, r, g, b);
			return 1;
		}
	}
	SysPrintf("[gx2gpu] fb16 layout NOT understood (bytes %04x %04x %04x): RGBA8 o_fb\n", m[0], m[1], m[2]);
	return 0;
}

static int gpu_init_ops(void)
{
	GX2AttribStream at[16];
	uint32_t fsize;
	int l0, l1, l2, l3, l4, l5;

	{ extern int wiiu_cfg_has(const char *);
	  if (gx2_on_cemu < 0) gx2_on_cemu = (OSGetCodegenCore() == 0);
	  static int cal = -1;
	  o_fb_bpp = 4;
	  if (gx2_hires == 4 && !gx2_on_cemu)
		{ if (cal < 0) cal = fb16_calibrate(); if (cal > 0) o_fb_bpp = 2; } gx2_bfb_eval(); }
	o_vs = load_vs(0, psx_op_gsh); o_ps = load_ps(0, o_fb_bpp == 2 ? psx_op16_gsh : psx_op_gsh);
	if (!o_vs || !o_ps) { SysPrintf("[gx2gpu] op shader load failed\n"); return -1; }
	o_psf = load_ps(0, o_fb_bpp == 2 ? psx_opf16_gsh : psx_opf_gsh); o_psfn = load_ps(0, o_fb_bpp == 2 ? psx_opfn16_gsh : psx_opfn_gsh);
	{ extern int wiiu_cfg_has(const char *);
	  gx2_opfast = (o_psf && o_psfn) ? 1 : 0;
	  SysPrintf("[gx2gpu] op fast-PS %s\n", gx2_opfast ? "on" : "off"); }
	{
	  int par = 1;
	  o_psv1 = par ? load_ps(0, o_fb_bpp == 2 ? psx_opv1p16_gsh : psx_opv1p_gsh) : NULL; if (par && !o_psv1) SysPrintf("[gx2gpu] op V1 fetch par LOAD FAILED, stock kept\n");
	  if (!o_psv1) par = 0;
	  v1s_par = par; SysPrintf("[gx2gpu] op V1 fetch %s\n", par ? "par (psx_opv1p)" : "seq (stock psx_opv1)"); }
	{
	  const char *why = !v1s_par ? "V1 par off" : gx2_opfast <= 0 ? "V1 off" : NULL;
	  o_psv1sv = why ? NULL : load_ps(0, o_fb_bpp == 2 ? psx_opv1sv16_gsh : psx_opv1sv_gsh); o_psv1sn = why ? NULL : load_ps(0, o_fb_bpp == 2 ? psx_opv1sn16_gsh : psx_opv1sn_gsh);
	  if (!why && (!o_psv1sv || !o_psv1sn)) { why = "LOAD FAILED"; ps_free(&o_psv1sv); ps_free(&o_psv1sn); }
	  gx2_v1skip = why ? 0 : 1; ovl_on_lever(&v1s_unproven, gx2_v1skip);
	  gx2_v1sprof = 0; gx2_v1sdry = 0; ovl_fast = 1; gx2_v1sxchk = 0; gx2_v1sxinj = 0;
	  if (gx2_v1sxchk && gx2_hotp && !v1s_ovm.mir) { ovl_map_t *mr = (ovl_map_t *)calloc(1, sizeof *mr); if (mr) { memcpy(mr, &v1s_ovm, sizeof *mr); mr->mir = NULL; v1s_ovm.mir = mr; } else gx2_v1sxchk = gx2_v1sxinj = 0; }
	  if (!gx2_v1sxchk && gx2_hotp && v1s_ovm.mir) { free(v1s_ovm.mir); v1s_ovm.mir = NULL; }
	  if (why) SysPrintf("[gx2gpu] op V1 overlay skip off (%s)\n", why);
	  else if (gx2_v1sdry) SysPrintf("[gx2gpu] op V1 overlay skip on (dry: work only, par shader%s%s)\n", ovl_fast ? "" : ", nofast", gx2_v1sxchk ? ", xchk" : "");
	  else SysPrintf("[gx2gpu] op V1 overlay skip on (clean -> psx_opv1sv, no-r2 -> psx_opv1sn, else psx_opv1p)\n");
	} o_psv1b = load_ps(0, o_fb_bpp == 2 ? psx_opv1b16_gsh : psx_opv1b_gsh); o_psv1t = load_ps(0, o_fb_bpp == 2 ? psx_opv1t16_gsh : psx_opv1t_gsh);
	o_psv1bt = load_ps(0, o_fb_bpp == 2 ? psx_opv1bt16_gsh : psx_opv1bt_gsh); o_psv1e = load_ps(0, o_fb_bpp == 2 ? psx_opv1e16_gsh : psx_opv1e_gsh);
	o_psk1 = load_ps(0, o_fb_bpp == 2 ? psx_mkk116_gsh : psx_mkk1_gsh);
	o_psv0m = load_ps(0, o_fb_bpp == 2 ? psx_opv0m16_gsh : psx_opv0m_gsh);
	o_psu0 = load_ps(0, o_fb_bpp == 2 ? psx_opu016_gsh : psx_opu0_gsh);
	o_psv0mh = load_ps(0, o_fb_bpp == 2 ? psx_opv0mh16_gsh : psx_opv0mh_gsh);
	o_psv1fa = load_ps(0, o_fb_bpp == 2 ? psx_opv1fa16_gsh : psx_opv1fa_gsh);
	o_psv1fab = load_ps(0, o_fb_bpp == 2 ? psx_opv1fab16_gsh : psx_opv1fab_gsh);
	{ extern int wiiu_cfg_has(const char *);
	  gx2_opv1 = (gx2_opfast > 0 && o_psv1) ? 1 : 0; SysPrintf("[gx2gpu] op V1-PS %s\n", gx2_opv1 ? "on (plain textured-opaque ops)" : "off");
	  gx2_opv1b = (gx2_opv1 > 0 && o_psv1b) ? 1 : 0; gx2_opv1t = (gx2_opv1 > 0 && o_psv1t) ? 1 : 0;
	  if (!o_psv1bt) gx2_opv1b = gx2_opv1t = 0; {
	    const char *ew = gx2_opv1 <= 0 ? "V1 off" : !v1s_par ? "V1 par off (par load failed)" : !o_psv1e ? "LOAD FAILED" : NULL;
	    gx2_opv1e = ew ? 0 : 1; SysPrintf("[gx2gpu] op V1e-PS %s (8bpp blend-0 ops, par only)\n", ew ? "off" : "on"); if (ew) SysPrintf("[gx2gpu] op V1e off because: %s\n", ew); } SysPrintf("[gx2gpu] op V1x-PS band(V1b) %s, window(V1t) %s\n", gx2_opv1b ? "on" : "off", gx2_opv1t ? "on" : "off");
	  gx2_opv0m = (gx2_opfast > 0 && o_psv0m) ? 1 : 0; gx2_opv0d = 0;
	  SysPrintf("[gx2gpu] op V0m-PS %s (untextured mask-snapshot ops)%s\n", gx2_opv0m ? "on" : "off", gx2_opv0d ? " + V0d mode-32" : "");
	  gx2_opu0 = (gx2_opfast > 0 && o_psu0) ? 1 : 0; gx2_opv0mh = (gx2_opv0m > 0 && o_psv0mh) ? 1 : 0;
	  if (!gx2_opu0) ps_free(&o_psu0);
	  if (!gx2_opv0mh) ps_free(&o_psv0mh); {
	  SysPrintf("[gx2gpu] op U0-PS %s (untextured final-mode-0 ops, float tail), V0mH-PS %s (V0m mode 48 blend 2 dither + floor, float tail)\n", gx2_opu0 ? "on" : "off", gx2_opv0mh ? "on" : "off");
	  gx2_opv1fa = (gx2_opfast > 0 && o_psv1fa) ? 1 : 0; SysPrintf("[gx2gpu] op V1fa-PS %s (textured 4bpp dst-feedback ops)\n", gx2_opv1fa ? "on" : "off");
	  gx2_opv1fab = (gx2_opv1fa > 0 && o_psv1fab) ? 1 : 0; SysPrintf("[gx2gpu] op V1fab-PS %s (band dst-feedback ops)\n", gx2_opv1fab ? "on" : "off");
	  const char *fw = gx2_opv1fa <= 0 ? "V1fa off" : gx2_v1skip <= 0 ? "V1 skip off" : NULL;
	    o_psv1fasv = fw ? NULL : load_ps(0, o_fb_bpp == 2 ? psx_opv1fasv16_gsh : psx_opv1fasv_gsh); o_psv1fasn = fw ? NULL : load_ps(0, o_fb_bpp == 2 ? psx_opv1fasn16_gsh : psx_opv1fasn_gsh);
	    o_psv1fabsv = (fw || gx2_opv1fab <= 0) ? NULL : load_ps(0, o_fb_bpp == 2 ? psx_opv1fabsv16_gsh : psx_opv1fabsv_gsh); o_psv1fabsn = (fw || gx2_opv1fab <= 0) ? NULL : load_ps(0, o_fb_bpp == 2 ? psx_opv1fabsn16_gsh : psx_opv1fabsn_gsh);
	    if (!fw && (!o_psv1fasv || !o_psv1fasn || (gx2_opv1fab > 0 && (!o_psv1fabsv || !o_psv1fabsn)))) { fw = "LOAD FAILED"; ps_free(&o_psv1fasv); ps_free(&o_psv1fasn); ps_free(&o_psv1fabsv); ps_free(&o_psv1fabsn); }
	    gx2_v1fas = fw ? 0 : 1; for (int b = 0; b < 2; b++) for (int i = 0; i < 3; i++) ps_free(&o_psv1fx[b][i]); gx2_v1fx = 0;
	    if (!fw && o_fb_bpp == 2)
		{ o_psv1fx[0][0] = load_ps(0, psx_opv1fxsv16_gsh);   o_psv1fx[0][1] = load_ps(0, psx_opv1fxsv16k4d_gsh);  o_psv1fx[0][2] = load_ps(0, psx_opv1fxsv16k4n_gsh); o_psv1fx[1][0] = load_ps(0, psx_opv1fxbsv16_gsh);  o_psv1fx[1][1] = load_ps(0, psx_opv1fxbsv16k4d_gsh); o_psv1fx[1][2] = load_ps(0, psx_opv1fxbsv16k4n_gsh); gx2_v1fx = 1; for (int b = 0; b < 2; b++) for (int i = 0; i < 3; i++) if (!o_psv1fx[b][i]) gx2_v1fx = 0; if (!gx2_v1fx) for (int b = 0; b < 2; b++) for (int i = 0; i < 3; i++) ps_free(&o_psv1fx[b][i]); } SysPrintf("[gx2gpu] op V1fx %s (float-tail V1fa/V1fab vram-only FB16 binaries)\n", gx2_v1fx ? "on" : "off");
	    gx2_rts0 = 1; if (fw) SysPrintf("[gx2gpu] op V1fa overlay skip off (%s)\n", fw); else SysPrintf("[gx2gpu] op V1fa overlay skip on (clean -> psx_opv1fasv, no-r2 -> psx_opv1fasn, else psx_opv1fa)%s\n", gx2_v1sdry ? " (dry: choose only, stock shader)" : ""); SysPrintf("[gx2gpu] rtsync B0 (vram-only groups declare no RT sampling) %s\n", gx2_rts0 ? "on" : "off");
	    } }
	l0 = attr_loc(o_vs, "a_pos", 0);
	l1 = attr_loc(o_vs, "a_uv", 1);
	l2 = attr_loc(o_vs, "a_col", 2);
	l3 = attr_loc(o_vs, "a_xf", 3);
	l4 = attr_loc(o_vs, "a_pm", 4);
	l5 = attr_loc(o_vs, "a_md", 5);
	at[0] = (GX2AttribStream){ (uint32_t)l0, 0, 0,
		GX2_ATTRIB_FORMAT_FLOAT_32_32, GX2_ATTRIB_INDEX_PER_VERTEX, 0,
		GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_0, GX2_SQ_SEL_1),
		GX2_ENDIAN_SWAP_DEFAULT };
	at[1] = (GX2AttribStream){ (uint32_t)l1, 1, 0,
		GX2_ATTRIB_FORMAT_FLOAT_32_32, GX2_ATTRIB_INDEX_PER_VERTEX, 0,
		GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_0, GX2_SQ_SEL_1),
		GX2_ENDIAN_SWAP_DEFAULT };
	at[2] = (GX2AttribStream){ (uint32_t)l2, 2, 0,
		GX2_ATTRIB_FORMAT_UNORM_8_8_8_8, GX2_ATTRIB_INDEX_PER_VERTEX, 0,
		GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_Z, GX2_SQ_SEL_W),
		GX2_ENDIAN_SWAP_DEFAULT };
	at[3] = (GX2AttribStream){ (uint32_t)l3, 3, 0,
		GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32, GX2_ATTRIB_INDEX_PER_VERTEX, 0,
		GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_Z, GX2_SQ_SEL_W),
		GX2_ENDIAN_SWAP_DEFAULT };
	at[4] = (GX2AttribStream){ (uint32_t)l4, 3, 16,
		GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32, GX2_ATTRIB_INDEX_PER_VERTEX, 0,
		GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_Z, GX2_SQ_SEL_W),
		GX2_ENDIAN_SWAP_DEFAULT };
	at[5] = (GX2AttribStream){ (uint32_t)l5, 3, 32,
		GX2_ATTRIB_FORMAT_FLOAT_32_32, GX2_ATTRIB_INDEX_PER_VERTEX, 0,
		GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_0, GX2_SQ_SEL_1),
		GX2_ENDIAN_SWAP_DEFAULT };
	static const char *qe_names[8] = {
		"a_qe0a", "a_qe0b", "a_qe1a", "a_qe1b",
		"a_qe2a", "a_qe2b", "a_qe3a", "a_qe3b" };
	for (int i = 0; i < 8; i++)
		at[6 + i] = (GX2AttribStream){
			(uint32_t)attr_loc(o_vs, qe_names[i], 6 + i),
			3, 40 + i * 16,
			GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32,
			GX2_ATTRIB_INDEX_PER_VERTEX, 0,
			GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
				GX2_SQ_SEL_Z, GX2_SQ_SEL_W),
			GX2_ENDIAN_SWAP_DEFAULT };
	static const char *qs_names[2] = { "a_qs0", "a_qs1" };
	for (int i = 0; i < 2; i++)
		at[14 + i] = (GX2AttribStream){
			(uint32_t)attr_loc(o_vs, qs_names[i], 14 + i),
			3, 168 + i * 16,
			GX2_ATTRIB_FORMAT_FLOAT_32_32_32_32,
			GX2_ATTRIB_INDEX_PER_VERTEX, 0,
			GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y,
				GX2_SQ_SEL_Z, GX2_SQ_SEL_W),
			GX2_ENDIAN_SWAP_DEFAULT };
	fsize = GX2CalcFetchShaderSizeEx(16, GX2_FETCH_SHADER_TESSELLATION_NONE,
		GX2_TESSELLATION_MODE_DISCRETE);
	o_fetch_prog = memalign(GX2_SHADER_PROGRAM_ALIGNMENT, fsize);
	if (!o_fetch_prog) return -1;
	GX2InitFetchShaderEx(&o_fetch, o_fetch_prog, 16, at,
		GX2_FETCH_SHADER_TESSELLATION_NONE,
		GX2_TESSELLATION_MODE_DISCRETE);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, o_fetch_prog, fsize);

	p_ps = load_ps(0, psx_rgba_gsh);
	if (!p_ps) {
		SysPrintf("[gx2gpu] present ps load failed\n");
		return -1;
	}
	{ extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi3] shaders\n"); }

	{ const GX2SurfaceFormat want = o_fb_bpp == 2 ? GX2_SURFACE_FORMAT_UNORM_R5_G5_B5_A1 : GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
	  if (o_fbt.surface.image && o_fbt.surface.format != want) rt_free(&o_fbt, &o_fb); }
	if (!rt_keep(&o_fbt, &o_fb, VRAM_W * gx2_hires,
		     VRAM_H * gx2_vres + fb_xrow())) {
		memset(&o_fbt, 0, sizeof o_fbt);
		memset(&o_fb, 0, sizeof o_fb);
		o_fbt.surface.width = VRAM_W * gx2_hires;
		o_fbt.surface.height = VRAM_H * gx2_vres + fb_xrow();
		o_fbt.surface.format = o_fb_bpp == 2 ? GX2_SURFACE_FORMAT_UNORM_R5_G5_B5_A1 : GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
		o_fbt.surface.depth = 1;
		o_fbt.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
		o_fbt.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
		o_fbt.surface.mipLevels = 1;
		o_fbt.surface.use = GX2_SURFACE_USE_TEXTURE |
			GX2_SURFACE_USE_COLOR_BUFFER;
		o_fbt.viewNumMips = 1;
		o_fbt.viewNumSlices = 1;
		o_fbt.compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G,
			GX2_SQ_SEL_B, GX2_SQ_SEL_A);
		GX2CalcSurfaceSizeAndAlignment(&o_fbt.surface);
		GX2InitTextureRegs(&o_fbt);
		o_fb.surface = o_fbt.surface;
		o_fb.viewNumSlices = 1; GX2InitColorBufferRegs(&o_fb);
		{ extern int wiiu_cfg_has(const char *);
		  const uint32_t fl = gx2_rt_mem2 | GX2R_RESOURCE_BIND_TEXTURE | GX2R_RESOURCE_BIND_COLOR_BUFFER | GX2R_RESOURCE_USAGE_CPU_WRITE | GX2R_RESOURCE_USAGE_CPU_READ | GX2R_RESOURCE_USAGE_GPU_WRITE | GX2R_RESOURCE_USAGE_GPU_READ;
		  o_fb_m1 = NULL;
		  if (gx2_on_cemu < 0) gx2_on_cemu = (OSGetCodegenCore() == 0);
		  if (!gx2_on_cemu)
			{ o_fb_m1 = WIIU_GfxHeap_MEM1Alloc(o_fbt.surface.alignment, o_fbt.surface.imageSize);
			if (o_fb_m1 && !o_fb_bak && !(o_fb_bak = memalign(256, o_fbt.surface.imageSize))) {
				WIIU_GfxHeap_MEM1Free(o_fb_m1); o_fb_m1 = NULL; }
			if (o_fb_m1 && !GX2RCreateSurfaceUserMemory(&o_fbt.surface, (uint8_t *)o_fb_m1, NULL, fl)) {
				WIIU_GfxHeap_MEM1Free(o_fb_m1); o_fb_m1 = NULL; }
		  }
		  SysPrintf("[gx2gpu] o_fb %ux%u %u kB in %s %08x\n", (unsigned)o_fbt.surface.width,
			    (unsigned)o_fbt.surface.height, (unsigned)(o_fbt.surface.imageSize >> 10),
			    o_fb_m1 ? "MEM1" : "MEM2", (unsigned)(uintptr_t)o_fb_m1);
		  if (!o_fb_m1 && !rt_create(&o_fbt.surface, fl, RP_FB)) {
			SysPrintf("[gx2gpu] o_fb surface alloc fail\n");
			return -1;
		  } }
		if (!GX2RCreateSurfaceUserMemory(&o_fb.surface,
			o_fbt.surface.image, o_fbt.surface.mipmaps,
			o_fbt.surface.resourceFlags)) {
			GX2RDestroySurfaceEx(&o_fbt.surface, 0);
			SysPrintf("[gx2gpu] o_fb cbuf alloc fail\n");
			return -1;
		}
		if (o_fb_restore && o_fb_bak) memset(o_fbt.surface.image, 0, o_fbt.surface.imageSize);
		else gz_zero(&o_fb, &o_fbt);
		if (o_fb_restore && o_fb_bak) {
			memcpy(o_fbt.surface.image, o_fb_bak, o_fbt.surface.imageSize);
			o_fb_restore = 0;
			SysPrintf("[gx2gpu] fbmem1 resume: o_fb restored from the backup (%u kB)\n",
				  (unsigned)(o_fbt.surface.imageSize >> 10));
		}
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			o_fbt.surface.image, o_fbt.surface.imageSize);
	} else {
		SysPrintf("[gx2gpu] targets kept: contents kept\n");
	} { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi4] o_fb\n"); } if (!rt_keep(&o_mirror_t, &o_mirror, VRAM_W * gx2_hires,
		     VRAM_H * gx2_vres + fb_xrow())) {
		memset(&o_mirror_t, 0, sizeof o_mirror_t);
		memset(&o_mirror, 0, sizeof o_mirror);
		o_mirror_t.surface.width = VRAM_W * gx2_hires;
		o_mirror_t.surface.height = VRAM_H * gx2_vres + fb_xrow();
		o_mirror_t.surface.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
		o_mirror_t.surface.depth = 1;
		o_mirror_t.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
		o_mirror_t.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
		o_mirror_t.surface.mipLevels = 1;
		o_mirror_t.surface.use = GX2_SURFACE_USE_TEXTURE |
			GX2_SURFACE_USE_COLOR_BUFFER;
		o_mirror_t.viewNumMips = 1;
		o_mirror_t.viewNumSlices = 1;
		o_mirror_t.compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G,
			GX2_SQ_SEL_B, GX2_SQ_SEL_A);
		GX2CalcSurfaceSizeAndAlignment(&o_mirror_t.surface);
		GX2InitTextureRegs(&o_mirror_t);
		o_mirror.surface = o_mirror_t.surface;
		o_mirror.viewNumSlices = 1;
		GX2InitColorBufferRegs(&o_mirror);
		if (!rt_create(&o_mirror_t.surface,
			gx2_rt_mem2 |
			GX2R_RESOURCE_BIND_TEXTURE |
			GX2R_RESOURCE_BIND_COLOR_BUFFER |
			GX2R_RESOURCE_USAGE_GPU_WRITE |
			GX2R_RESOURCE_USAGE_GPU_READ, RP_MIR)) {
			SysPrintf("[gx2gpu] o_mirror surface alloc fail\n");
			return -1;
		}
		if (!GX2RCreateSurfaceUserMemory(&o_mirror.surface,
			o_mirror_t.surface.image, o_mirror_t.surface.mipmaps,
			o_mirror_t.surface.resourceFlags)) {
			GX2RDestroySurfaceEx(&o_mirror_t.surface, 0);
			SysPrintf("[gx2gpu] o_mirror cbuf alloc fail\n");
			return -1;
		}
		gz_zero(&o_mirror, &o_mirror_t);
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			o_mirror_t.surface.image, o_mirror_t.surface.imageSize);
	}
	{ extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi5] o_mirror\n"); }
	if (!rt_keep(&o_mask_t, &o_mask, VRAM_W * gx2_hires,
		     VRAM_H * gx2_vres + fb_xrow())) {
		memset(&o_mask_t, 0, sizeof o_mask_t);
		memset(&o_mask, 0, sizeof o_mask);
		o_mask_t.surface.width = VRAM_W * gx2_hires;
		o_mask_t.surface.height = VRAM_H * gx2_vres + fb_xrow();
		o_mask_t.surface.format = GX2_SURFACE_FORMAT_UNORM_R8;
		o_mask_t.surface.depth = 1;
		o_mask_t.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
		if (msktile_on())
			o_mask_t.surface.tileMode = GX2_TILE_MODE_DEFAULT;
		else
			o_mask_t.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
		o_mask_t.surface.mipLevels = 1;
		o_mask_t.surface.use = GX2_SURFACE_USE_TEXTURE |
			GX2_SURFACE_USE_COLOR_BUFFER;
		o_mask_t.viewNumMips = 1;
		o_mask_t.viewNumSlices = 1;
		o_mask_t.compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_0,
			GX2_SQ_SEL_0, GX2_SQ_SEL_1);
		GX2CalcSurfaceSizeAndAlignment(&o_mask_t.surface);
		if (msktile_on())
			SysPrintf("[msktile] o_mask tile mode=%d size=%u align=%u\n",
				  (int)o_mask_t.surface.tileMode,
				  (unsigned)o_mask_t.surface.imageSize,
				  (unsigned)o_mask_t.surface.alignment);
		GX2InitTextureRegs(&o_mask_t);
		o_mask.surface = o_mask_t.surface;
		o_mask.viewNumSlices = 1;
		GX2InitColorBufferRegs(&o_mask);
		if (!rt_create(&o_mask_t.surface,
			gx2_rt_mem2 |
			GX2R_RESOURCE_BIND_TEXTURE |
			GX2R_RESOURCE_BIND_COLOR_BUFFER |
			GX2R_RESOURCE_USAGE_GPU_WRITE |
			GX2R_RESOURCE_USAGE_GPU_READ, RP_MSK)) {
			SysPrintf("[gx2gpu] o_mask surface alloc fail\n");
			return -1;
		}
		if (!GX2RCreateSurfaceUserMemory(&o_mask.surface,
			o_mask_t.surface.image, o_mask_t.surface.mipmaps,
			o_mask_t.surface.resourceFlags)) {
			GX2RDestroySurfaceEx(&o_mask_t.surface, 0);
			SysPrintf("[gx2gpu] o_mask cbuf alloc fail\n");
			return -1;
		}
		gz_zero(&o_mask, &o_mask_t);
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			o_mask_t.surface.image, o_mask_t.surface.imageSize);
		gx2_mskp = gx2_hires > 1; s_x10.on = 0; s_x10.force = 0;
		s_x10.armed = 0; s_x10.job_arm = 0;
		{ if (s_x10.on) SysPrintf("[x10] lazy mask plane on%s\n", s_x10.force ? " (force: arm at the first stream)" : ""); }
		SysPrintf("[gx2gpu] mask plane %s\n", gx2_mskp ? "on" : "off"); }
	{ const int vkept = rt_keep(&o_vovr_t, &o_vovr, VRAM_W * gx2_hires, OVR_H * gx2_vres);
	  if (vkept && rt_keep_zero()) v1s_zero();
	  if (!vkept) {
		memset(&o_vovr_t, 0, sizeof o_vovr_t);
		memset(&o_vovr, 0, sizeof o_vovr);
		o_vovr_t.surface.width = VRAM_W * gx2_hires;
		o_vovr_t.surface.height = OVR_H * gx2_vres;
		o_vovr_t.surface.format =
			GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
		o_vovr_t.surface.depth = 1;
		o_vovr_t.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
		o_vovr_t.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
		o_vovr_t.surface.mipLevels = 1;
		o_vovr_t.surface.use = GX2_SURFACE_USE_TEXTURE |
			GX2_SURFACE_USE_COLOR_BUFFER;
		o_vovr_t.viewNumMips = 1;
		o_vovr_t.viewNumSlices = 1;
		o_vovr_t.compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G,
			GX2_SQ_SEL_B, GX2_SQ_SEL_A);
		GX2CalcSurfaceSizeAndAlignment(&o_vovr_t.surface);
		GX2InitTextureRegs(&o_vovr_t);
		o_vovr.surface = o_vovr_t.surface;
		o_vovr.viewNumSlices = 1;
		GX2InitColorBufferRegs(&o_vovr);
		if (!rt_create(&o_vovr_t.surface,
			gx2_rt_mem2 |
			GX2R_RESOURCE_BIND_TEXTURE |
			GX2R_RESOURCE_BIND_COLOR_BUFFER |
			GX2R_RESOURCE_USAGE_GPU_WRITE |
			GX2R_RESOURCE_USAGE_GPU_READ, RP_VOVR)) {
			SysPrintf("[gx2gpu] o_vovr surface alloc fail\n");
			return -1;
		}
		{ static char _bm[96]; extern void wiiu_log_write_safe(const char *);
		  snprintf(_bm, sizeof _bm, "[gi5a] vovr img=%08x sz=%08x\n",
			(unsigned)(uintptr_t)o_vovr_t.surface.image,
			(unsigned)o_vovr_t.surface.imageSize);
		  wiiu_log_write_safe(_bm); }
		if (!GX2RCreateSurfaceUserMemory(&o_vovr.surface,
			o_vovr_t.surface.image, o_vovr_t.surface.mipmaps,
			o_vovr_t.surface.resourceFlags)) {
			GX2RDestroySurfaceEx(&o_vovr_t.surface, 0);
			SysPrintf("[gx2gpu] o_vovr cbuf alloc fail\n");
			return -1;
		}
		{ extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi5b] vovr cb\n"); }
		gz_zero(&o_vovr, &o_vovr_t);
		v1s_zero();
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			o_vovr_t.surface.image, o_vovr_t.surface.imageSize);
		{ extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi5c] vovr inv\n"); }
		memset(vovr_fresh, 0, sizeof(vovr_fresh));
	  }
	}
	{ extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi6] o_vovr\n"); }
	if (!rt_keep(&o_park_t, NULL, 64, 64)) {
		memset(&o_park_t, 0, sizeof o_park_t);
		o_park_t.surface.width = 64;
		o_park_t.surface.height = 64;
		o_park_t.surface.format =
			GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
		o_park_t.surface.depth = 1;
		o_park_t.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
		o_park_t.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
		o_park_t.surface.mipLevels = 1;
		o_park_t.surface.use = GX2_SURFACE_USE_TEXTURE;
		o_park_t.viewNumMips = 1;
		o_park_t.viewNumSlices = 1;
		o_park_t.compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G,
			GX2_SQ_SEL_B, GX2_SQ_SEL_A);
		GX2CalcSurfaceSizeAndAlignment(&o_park_t.surface);
		GX2InitTextureRegs(&o_park_t);
		if (GX2RCreateSurface(&o_park_t.surface,
			gx2_rt_mem2 |
			GX2R_RESOURCE_BIND_TEXTURE |
			GX2R_RESOURCE_USAGE_CPU_WRITE |
			GX2R_RESOURCE_USAGE_GPU_READ)) {
			{ extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi6a] park ok\n"); }
			memset(o_park_t.surface.image, 0,
				o_park_t.surface.imageSize);
			GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
				o_park_t.surface.image,
				o_park_t.surface.imageSize);
			o_park_ok = 1;
		} else
			SysPrintf("[gx2gpu] o_park alloc fail\n");
	}
	{ extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[gi7] o_park\n"); }
	return 0;
}

static void opsc_dirty(void)
{
	GT_GUARD();
	s_opsc_dirty = 1;
	if (op_ps_is_variant(s_ps_cur)) {
		GX2SetPixelShader(o_ps);
		s_ps_cur = o_ps;
	}
}

static void set_op_state(void)
{
	GT_GUARD();
	GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_REGISTER);
	GX2SetFetchShader(&o_fetch);
	GX2SetVertexShader(o_vs);
	GX2SetPixelShader(o_ps);
	s_ps_cur = o_ps;
	GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xff, GX2_FALSE, GX2_TRUE);
	GX2SetBlendControl(GX2_RENDER_TARGET_1,
		GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
		GX2_BLEND_COMBINE_MODE_ADD, GX2_FALSE,
		GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
		GX2_BLEND_COMBINE_MODE_ADD);
	GX2SetBlendControl(GX2_RENDER_TARGET_2,
		GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
		GX2_BLEND_COMBINE_MODE_ADD, GX2_FALSE,
		GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
		GX2_BLEND_COMBINE_MODE_ADD);
	GX2SetPointSize((float)gx2_hires, (float)gx2_vres);
	GX2SetDepthOnlyControl(GX2_FALSE, GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS);
	GX2SetPolygonControl(GX2_FRONT_FACE_CCW, GX2_FALSE, GX2_FALSE,
		GX2_FALSE, GX2_POLYGON_MODE_TRIANGLE,
		GX2_POLYGON_MODE_TRIANGLE,
		GX2_FALSE, GX2_FALSE, GX2_FALSE);
	GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
	gv_flush_dirty();
	GX2SetPixelTexture(rep_tex(), 0);
	GX2SetPixelSampler(&g_samp, 0);
	if (gx2_park > 0) {
		GX2SetPixelTexture(rep_tex(), 1);
		GX2SetPixelSampler(&g_samp, 1);
		GX2SetPixelTexture(rep_tex(), 2);
		GX2SetPixelSampler(&g_samp, 2);
		GX2SetPixelTexture(rep_tex(), 3);
		GX2SetPixelSampler(&g_samp, 3);
	} else {
		GX2SetPixelTexture(&o_mirror_t, 1);
		GX2SetPixelSampler(&g_samp, 1);
		GX2SetPixelTexture(&o_fbt, 2);
		GX2SetPixelSampler(&g_samp, 2);
		GX2SetPixelTexture(&o_vovr_t, 3);
		GX2SetPixelSampler(&g_samp, 3);
	}
	if (o_mask_t.surface.image) {
		GX2SetPixelTexture(&o_mask_t, 4);
		GX2SetPixelSampler(&g_samp, 4);
	}
	GX2SetAttribBuffer(0, GX2_MK_END * 2 * sizeof(float),
		8, rep_xy);
	GX2SetAttribBuffer(1, GX2_MK_END * 2 * sizeof(float),
		8, rep_uv);
	GX2SetAttribBuffer(2, GX2_MK_END * sizeof(GX2VertColor),
		4, rep_col);
	GX2SetAttribBuffer(3, PRMSZ(o_prm, 50), 200, PRMB(o_prm, 50));
	s_opsc_dirty = 1;
	wiiu_gx2_ctx_drain();
}

static void set_blend(int blend, int textured)
{
	GT_GUARD();
	switch (blend) {
	case 1:
		GX2SetBlendControl(GX2_RENDER_TARGET_0,
			GX2_BLEND_MODE_SRC_ALPHA, GX2_BLEND_MODE_INV_SRC_ALPHA,
			GX2_BLEND_COMBINE_MODE_ADD, GX2_TRUE,
			GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_INV_SRC_ALPHA,
			GX2_BLEND_COMBINE_MODE_ADD);
		break;
	case 2:
		GX2SetBlendControl(GX2_RENDER_TARGET_0,
			GX2_BLEND_MODE_ONE,
			textured ? GX2_BLEND_MODE_SRC_ALPHA : GX2_BLEND_MODE_ONE,
			GX2_BLEND_COMBINE_MODE_ADD, GX2_TRUE,
			GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ONE,
			GX2_BLEND_COMBINE_MODE_ADD);
		break;
	case 3:
		GX2SetBlendControl(GX2_RENDER_TARGET_0,
			GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ONE,
			GX2_BLEND_COMBINE_MODE_REV_SUB, GX2_TRUE,
			GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ONE,
			GX2_BLEND_COMBINE_MODE_ADD);
		break;
	case 4:
		GX2SetBlendControl(GX2_RENDER_TARGET_0,
			textured ? GX2_BLEND_MODE_ONE : GX2_BLEND_MODE_SRC_ALPHA,
			textured ? GX2_BLEND_MODE_SRC_ALPHA : GX2_BLEND_MODE_ONE,
			GX2_BLEND_COMBINE_MODE_ADD, GX2_TRUE,
			GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ONE,
			GX2_BLEND_COMBINE_MODE_ADD);
		break;
	default:
		GX2SetBlendControl(GX2_RENDER_TARGET_0,
			GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
			GX2_BLEND_COMBINE_MODE_ADD, GX2_FALSE,
			GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
			GX2_BLEND_COMBINE_MODE_ADD);
		break;
	}
	wiiu_gx2_ctx_drain();
}

static void mskp_rt_at(int on, int ln)
{
	extern uint32_t OSGetCoreId(void);
	GT_GUARD();
	if (gx2_awr > 0) awr_ov[OSGetCoreId() % 3] = ln;
	if (!x10_rt2())
		on = 0;
	if (on)
		GX2SetColorBuffer(&o_mask, GX2_RENDER_TARGET_2);
	GX2SetTargetChannelMasks(GX2_CHANNEL_MASK_RGBA,
		GX2_CHANNEL_MASK_RGBA,
		on ? GX2_CHANNEL_MASK_R : (GX2ChannelMask)0,
		(GX2ChannelMask)0, (GX2ChannelMask)0, (GX2ChannelMask)0,
		(GX2ChannelMask)0, (GX2ChannelMask)0);
	mskp_on = on;
	if (gx2_awr > 0) awr_ov[OSGetCoreId() % 3] = 0;
}

static void park_rt1_at(int ln)
{
	extern uint32_t OSGetCoreId(void);
	if (gx2_awr > 0) awr_ov[OSGetCoreId() % 3] = ln;
	GX2SetColorBuffer(&o_mirror, GX2_RENDER_TARGET_1);
	GX2SetTargetChannelMasks(GX2_CHANNEL_MASK_RGBA,
		(GX2ChannelMask)0, (GX2ChannelMask)0, (GX2ChannelMask)0,
		(GX2ChannelMask)0, (GX2ChannelMask)0, (GX2ChannelMask)0,
		(GX2ChannelMask)0);
	if (gx2_awr > 0) awr_ov[OSGetCoreId() % 3] = 0;
}
#define park_rt1() park_rt1_at(__LINE__)
static int s_spk_rt1[3], s_spk_m1[3];
void wiiu_gx2gpu_park_rt1(void)
{
	const int c = (int)(OSGetCoreId() % 3);
	s_spk_rt1[c] = -1;
	v1s_sh[c].sci_ok = 0;
	if (gx2_v1skip <= 0 || v1s_rt1 == 0 || v1s_m1 == 0) return;
	s_spk_rt1[c] = v1s_rt1; s_spk_m1[c] = v1s_m1;
	park_rt1();
}
void wiiu_gx2gpu_unpark_rt1(void)
{
	const int c = (int)(OSGetCoreId() % 3);
	if (s_spk_rt1[c] < 0) return;
	if (s_spk_rt1[c] == 1) GX2SetColorBuffer(OP_RT1(), GX2_RENDER_TARGET_1);
	if (s_spk_m1[c] == 1) mskp_rt(mskp_on);
	s_spk_rt1[c] = -1;
}

static void blit_tex_quad(GX2ColorBuffer *cbuf,
	GX2Texture *tex, GX2PixelShader *ps,
	float dx0, float dy0, float dx1, float dy1,
	int sx, int sy, int sw, int sh)
{
	const float rts_dx0 = dx0, rts_dy0 = dy0, rts_dx1 = dx1, rts_dy1 = dy1;
	const int rts_sx = sx, rts_sy = sy, rts_sw = sw, rts_sh = sh;
	int dhs = (cbuf == &o_fb || cbuf == &o_stage || cbuf == &o_mirror ||
	           cbuf == &o_mask);
	int shs = (tex == &o_fbt || tex == &o_stage_t || tex == &o_mask_t);
	int dsc = dhs ? gx2_hires : 1, dscy = dhs ? gx2_vres : 1;
	int ssc = shs ? gx2_hires : 1, sscy = shs ? gx2_vres : 1;
	float cw = (float)cbuf->surface.width;
	float ch = (float)cbuf->surface.height;
	dx0 *= dsc; dx1 *= dsc;
	dy0 = dy0 * dscy + (float)(o_vyshift * dscy);
	dy1 = dy1 * dscy + (float)(o_vyshift * dscy);
	sx *= ssc; sy *= sscy; sw *= ssc; sh *= sscy;
	float x0 = dx0 / cw * 2.0f - 1.0f, x1 = dx1 / cw * 2.0f - 1.0f;
	float y0 = 1.0f - dy0 / ch * 2.0f, y1 = 1.0f - dy1 / ch * 2.0f;

	extern uint32_t OSGetCoreId(void);
	uint32_t core = OSGetCoreId() % 3;
	if (bl_lim[core] > 0 && we_marshal()) {
		if (bl_pos[core] + 6 > bl_lim[core]) {
			wf_set(WF_BLITRING);
			return;
		}
	} else if (bl_pos[core] + 6 > BL_RING_VERTS) {
		if (gx2_nopoke <= 0 && !GX2GetDisplayListWriteStatus())
			GX2DrawDone();
		bl_pos[core] = 0;
	}
	int v = bl_pos[core];
	bl_pos[core] += 6;
	float *xy = bl_xy[core] + v * 2, *uv = bl_uv[core] + v * 2;
	xy[0]=x0; xy[1]=y1;  xy[2]=x1; xy[3]=y1;  xy[4]=x1; xy[5]=y0;
	xy[6]=x0; xy[7]=y1;  xy[8]=x1; xy[9]=y0;  xy[10]=x0; xy[11]=y0;
	uv[0]=(float)sx;      uv[1]=(float)(sy+sh);
	uv[2]=(float)(sx+sw); uv[3]=(float)(sy+sh);
	uv[4]=(float)(sx+sw); uv[5]=(float)sy;
	uv[6]=(float)sx;      uv[7]=(float)(sy+sh);
	uv[8]=(float)(sx+sw); uv[9]=(float)sy;
	uv[10]=(float)sx;     uv[11]=(float)sy;
	attr_flush_inv(
		xy, 6 * 2 * sizeof(float));
	attr_flush_inv(
		uv, 6 * 2 * sizeof(float));
	o_mk_blits++;

	s_opsc_dirty = 1;
	GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_REGISTER);
	GX2SetFetchShader(&b_fetch);
	GX2SetVertexShader(g_vs);
	GX2SetPixelShader(ps);
	s_ps_cur = ps;
	GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xff, GX2_FALSE, GX2_TRUE);
	GX2SetDepthOnlyControl(GX2_FALSE, GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS);
	GX2SetPolygonControl(GX2_FRONT_FACE_CCW, GX2_FALSE, GX2_FALSE,
		GX2_FALSE, GX2_POLYGON_MODE_TRIANGLE,
		GX2_POLYGON_MODE_TRIANGLE,
		GX2_FALSE, GX2_FALSE, GX2_FALSE);
	GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
	GX2SetBlendControl(GX2_RENDER_TARGET_0,
		GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
		GX2_BLEND_COMBINE_MODE_ADD, GX2_FALSE,
		GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
		GX2_BLEND_COMBINE_MODE_ADD);
	GX2SetPixelTexture(tex, 0);
	GX2SetPixelSampler(&g_samp, 0);
	GX2SetAttribBuffer(0, sizeof bl_xy[0], 8, bl_xy[core]);
	GX2SetAttribBuffer(1, sizeof bl_uv[0], 8, bl_uv[core]);
	GX2SetScissor((uint32_t)dx0 < 0 ? 0 : (uint32_t)dx0,
		(uint32_t)dy0 < 0 ? 0 : (uint32_t)dy0,
		(uint32_t)(dx1 - dx0), (uint32_t)(dy1 - dy0));
	wiiu_gx2_ctx_drain();
	int mk_was = mskp_on; if (mk_was) mskp_rt(0);
	GX2SetColorBuffer(&o_mirror, GX2_RENDER_TARGET_1);
	if (rts_track) {
		if (cbuf == &o_fb || cbuf == &o_stage || cbuf == &o_mirror || cbuf == &o_mask) {
			float t[12];
			rts_wrect(5, (int)floorf(rts_dx0), (int)floorf(rts_dy0), (int)ceilf(rts_dx1), (int)ceilf(rts_dy1),
				  gx2_rtsync_chk ? t : NULL, 6);
		} else rts_wnone();
		if (tex == &o_fbt || tex == &o_stage_t || tex == &o_mask_t)
			rts_srect(rts_sx, rts_sy, rts_sx + rts_sw, rts_sy + rts_sh);
	}
	GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, v, 1);
	GX2SetColorBuffer(OP_RT1(), GX2_RENDER_TARGET_1);
	if (mk_was) mskp_rt(1);
	GX2SetAttribBuffer(0, GX2_MK_END * 2 * sizeof(float),
		8, gx2_xy);
	GX2SetAttribBuffer(1, GX2_MK_END * 2 * sizeof(float),
		8, gx2_uv);
	o_ndraws++;
}

static int mk_i0 = -1, mk_i1;
static int mk_v0b;
static int mk_sx, mk_sy, mk_sw, mk_sh;
static int mk_px;
static int mk_ux0, mk_uy0, mk_ux1, mk_uy1;
static int mk_stage_off;
static const uint16_t *mk_snap;
static int mk_snap_st;

static void marker_batch_draw(void);
static void sw_flush_wait(void); static unsigned mk_wraps;
static unsigned mkfc_n;
static void sw_add(int x0, int y0, int x1, int y1);
static int mk_wrap(void)
{
	mk_wraps++; wf_mkwrap_win++;
	if (o_mk_v > rep_nv) wf_mkneed_cur += (unsigned)(o_mk_v - rep_nv);
	if (gx2_mkwrapold) {
		if (gx2_nopoke <= 0)
			GX2DrawDone();
		return 1;
	}
	if (we_marshal()) { wf_set(WF_MKWRAP); return 0; }
	unsigned long long _wt0 = wiiu_tb_now();
	sw_flush_wait();
	wf_mkwait_ticks += wiiu_tb_now() - _wt0;
	return 1;
}

static int mk_reserve(void)
{
	GT_GUARD();
	if (o_mk_set != rep_sel) {
		o_mk_set = rep_sel;
		o_mk_v = rep_nv;
		o_mk_i = rep_ni;
		o_mk_blits = 0;
		mk_i0 = -1;
	}
	if (o_mk_v + 6 > GX2_MK_END) { marker_batch_draw();
		if (!mk_wrap())
			return 0;
		o_mk_v = rep_nv; o_mk_i = rep_ni;
		mk_i0 = -1;
		if (o_mk_v + 6 > GX2_MK_END) {
			if (++o_mk_dropped < 20)
				SysPrintf("[gx2gpu] marker dropped: pools full "
					"(nv=%d ni=%d)\n", rep_nv, rep_ni);
			return 0;
		}
	}
	return 1;
}

static void tex_inv_rows(void *image, uint32_t imageSize, uint32_t rb,
			 int y0, int y1)
{
	uint32_t off, len;
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, image, 64);
	if (gx2_on_cemu) return;
	if (y1 <= y0) return;
	if (y0 < 0) y0 = 0;
	off = (uint32_t)y0 * rb;
	len = (uint32_t)(y1 - y0) * rb;
	if (off >= imageSize) return;
	if (len > imageSize - off) len = imageSize - off;
	if (gx2_dcflush > 0) {
		DCFlushRange((uint8_t *)image + off, len);
		if (gx2_dcflush < 2)
			return;
	}
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
		(uint8_t *)image + off, len);
}

static void gv_foreign_mark(int x0, int y0, int x1, int y1)
{
	uint64_t *m = gv_foreign[rep_sel];
	int w0, w1, w;
	if (y0 < 0) y0 = 0;
	if (y1 > VRAM_H) y1 = VRAM_H;
	if (y1 <= y0) return;
	if (x0 < 0) x0 = 0;
	if (x1 > VRAM_W) x1 = VRAM_W;
	if (x1 > x0)
		for (w = y0 >> 2; w <= (y1 - 1) >> 2 && w < 128; w++) {
			if (s_fp0[rep_sel][w] > x0) s_fp0[rep_sel][w] = x0;
			if (s_fp1[rep_sel][w] < x1) s_fp1[rep_sel][w] = x1;
		}
	w0 = y0 >> 6; w1 = (y1 - 1) >> 6;
	for (w = w0; w <= w1; w++) {
		uint64_t lo = (w == w0) ? ~0ull << (y0 & 63) : ~0ull;
		uint64_t hi = (w == w1) ? ~0ull >> (63 - ((y1 - 1) & 63))
					: ~0ull;
		m[w] |= lo & hi;
	}
}
static void gv_foreign_reset(int b)
{
	memset(gv_foreign[b], 0, sizeof gv_foreign[0]);
	for (int i = 0; i < 128; i++)
		s_fp0[b][i] = VRAM_W, s_fp1[b][i] = 0;
}

static void gv_dirty_rows_b(int b, int y0, int y1)
{
	uint64_t *m = gv_dirty[b & 1];
	int w0, w1, w;
	if (y0 < 0) y0 = 0;
	if (y1 > VRAM_H) y1 = VRAM_H;
	if (y1 <= y0) return;
	w0 = y0 >> 6; w1 = (y1 - 1) >> 6;
	for (w = w0; w <= w1; w++) {
		uint64_t lo = (w == w0) ? ~0ull << (y0 & 63) : ~0ull;
		uint64_t hi = (w == w1) ? ~0ull >> (63 - ((y1 - 1) & 63))
					: ~0ull;
		m[w] |= lo & hi;
	}
}
static void gv_dirty_rows(int y0, int y1)
{
	gv_dirty_rows_b(rep_sel, y0, y1);
}

static GX2Texture *rep_tex(void)
{
	return (gx2_texrot > 0 && g_vram_t[rep_sel].surface.image)
		? &g_vram_t[rep_sel] : &g_vram[rep_sel];
}

static void gv_flush_dirty(void)
{
	GT_GUARD();
	uint64_t *m = gv_dirty[rep_sel];
	GX2Surface *sf = &g_vram[rep_sel].surface;
	int w;
	if (gx2_texrot > 0 && gvrot_pending &&
	    gvrot_base[rep_sel] && g_vram_t[rep_sel].surface.image) {
		unsigned s = gvrot_seq++ % GVROT_SLOTS;
		uint8_t *slot = (uint8_t *)gvrot_base[rep_sel] + (size_t)s * gvrot_pitch[rep_sel];
		memcpy(slot, sf->image, sf->imageSize); DCFlushRange(slot, sf->imageSize);
		g_vram_t[rep_sel].surface.image = slot;
		GX2InitTextureRegs(&g_vram_t[rep_sel]);
		gvrot_pending = 0;
	}
	if (gx2_fullinv > 0 && !gx2_on_cemu) {
		int any = 0, y0 = 512, y1 = 0;
		for (w = 0; w < 8; w++) if (m[w]) {
			any = 1;
			if (y0 > w * 64) y0 = w * 64;
			y1 = w * 64 + 64;
			m[w] = 0;
		}
		if (any && sf->image) {
			if (gx2_dcflush > 0) {
				uint32_t rb = sf->pitch * 2;
				uint32_t off = (uint32_t)y0 * rb;
				uint32_t len = (uint32_t)(y1 - y0) * rb;
				if (off + len > sf->imageSize)
					len = sf->imageSize - off;
				DCFlushRange((uint8_t *)sf->image + off, len);
			}
			GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
				sf->image, sf->imageSize);
		}
		return;
	}
	for (w = 0; w < 8; w++) {
		uint64_t bits = m[w];
		if (!bits) continue;
		m[w] = 0;
		while (bits) {
			int r0 = __builtin_ctzll(bits);
			uint64_t rest = bits >> r0;
			int len = (rest == ~0ull) ? 64
				: __builtin_ctzll(~rest);
			tex_inv_rows(sf->image, sf->imageSize,
				sf->pitch * 2,
				(w << 6) + r0, (w << 6) + r0 + len);
			bits &= ~(((len == 64) ? ~0ull
				: ((1ull << len) - 1)) << r0);
		}
	}
}

static int vseg_cmp(const uint8_t *a, const uint8_t *b, size_t n)
{
	if ((((uintptr_t)a ^ (uintptr_t)b) & 7) == 0) {
		while (n && ((uintptr_t)a & 7)) {
			if (*a != *b) return 1;
			a++; b++; n--;
		}
		const uint64_t *wa = (const uint64_t *)a;
		const uint64_t *wb = (const uint64_t *)b;
		while (n >= 8) {
			if (*wa++ != *wb++) return 1;
			n -= 8;
		}
		a = (const uint8_t *)wa; b = (const uint8_t *)wb;
	}
	while (n--)
		if (*a++ != *b++) return 1;
	return 0;
}
static uint64_t vseg_hash(const uint16_t *a, int na,
			const uint16_t *b, int nb)
{
	uint64_t h = 0x9e3779b97f4a7c15ull ^ ((uint64_t)na << 1) ^ nb;
	for (int s = 0; s < 2; s++) {
		const uint16_t *p = s ? b : a;
		int n = s ? nb : na;
		uint64_t w;
		while (n > 0 && (uintptr_t)p & 7) {
			h = (h << 7 | h >> 57) ^ *p++;
			n--;
		}
		while (n >= 4) {
			memcpy(&w, p, 8);
			h = (h << 7 | h >> 57) ^ w;
			p += 4; n -= 4;
		}
		while (n-- > 0)
			h = (h << 7 | h >> 57) ^ *p++;
	}
	return h;
}
static int gx2_nomrghash = -1;
static int gx2_drtight_on(void)
{
	static int on = -1;
	if (on < 0) {
		extern int wiiu_cfg_has(const char *);
		on = !wiiu_cfg_has("gx2nodrtight");
	}
	return on;
}
static int gx2_drpoison_on(void)
{
	static int on = -1;
	if (on < 0) {
		extern int wiiu_cfg_has(const char *);
		on = gx2_drtight_on() && wiiu_cfg_has("gx2drpoison");
	}
	return on;
}
static int gx2_drshrink_on(void)
{
	static int on = -1;
	if (on < 0) {
		extern int wiiu_cfg_has(const char *);
		on = gx2_drtight_on() && wiiu_cfg_has("gx2drshrink");
	}
	return on;
}
static int gx2_nodrfbq_on(void)
{
	static int on = -1;
	if (on < 0) {
		extern int wiiu_cfg_has(const char *);
		on = gx2_drtight_on() && wiiu_cfg_has("gx2nodrfbq");
	}
	return on;
}
static int gx2_drtcls_on(void)
{
	static int on = -1;
	if (on < 0) {
		extern int wiiu_cfg_has(const char *);
		on = gx2_drtight_on() && wiiu_cfg_has("gx2drtcls");
	}
	return on;
}
static int s_da_on = -1, s_da_pc, s_da_nostale;
static void gx2_drsaud_init(void)
{
	extern int wiiu_cfg_has(const char *);
	extern void SysPrintf(const char *fmt, ...);
	s_da_on = wiiu_cfg_has("gx2drsaud");
	s_da_pc = s_da_on && wiiu_cfg_has("gx2drsaudpc");
	s_da_nostale = gx2_drtight_on() && wiiu_cfg_has("gx2drtnostale");
	if (s_da_on || s_da_nostale)
		SysPrintf("[drsaud] ARMED aud=%d pc=%d nostale=%d\n", s_da_on, s_da_pc, s_da_nostale);
}
static inline int gx2_drsaud_on(void)
{
	if (s_da_on < 0) gx2_drsaud_init();
	return s_da_on;
}
static inline int gx2_drsaudpc_on(void) { return s_da_pc; }
static inline int gx2_drtnostale_on(void)
{
	if (s_da_on < 0) gx2_drsaud_init();
	return s_da_nostale;
}
static uint32_t s_aud_map[(VRAM_W / 4) * (VRAM_H / 4) / 32];
static uint8_t s_aud_age[2][(VRAM_W / 4) * (VRAM_H / 4)];
static int s_aud_fresh;
static volatile unsigned s_da_syncs, s_da_pht, s_da_cells, s_da_stale, s_da_stale_syncs, s_da_fr, s_da_box,
			 s_da_pcn, s_da_stale_t, s_da_maxage;
static volatile unsigned long long s_dt_build_tb, s_dt_tsync_tb, s_dt_lsync_tb;
static volatile unsigned s_dt_syncs, s_dt_rearm, s_dt_rows, s_dt_cells_t,
			 s_dt_cells_l, s_dt_poison, s_dt_pt, s_dt_pb,
			 s_dt_pg, s_dt_psyncs, s_dt_tsyncs, s_dt_stsyncs;
static volatile unsigned s_dt_fbq_rects, s_dt_fbq_out, s_dt_tbuilds, s_dt_stale_patch;
static volatile unsigned s_dt_tentries, s_dt_tails, s_dt_lb, s_dt_l0forced;
static int gx2wtl_on;
static volatile unsigned long long gx2wtl_drs_tb;
static volatile unsigned s_dtr[7][2];
static char s_da_line[320];
static void wiiu_drsaud_print(void)
{
	static unsigned p[9];
	if (!gx2_drsaud_on()) return;
	unsigned c[9] = { s_da_syncs, s_da_pht, s_da_cells, s_da_stale, s_da_stale_syncs, s_da_fr, s_da_box,
			  s_da_pcn, s_da_stale_t };
	unsigned mx = s_da_maxage;
	s_da_maxage = 0;
	snprintf(s_da_line, sizeof s_da_line,
		 "[drsaud] on=1 ph_t=%u syncs=%u rd_cells=%u stale_rd=%u stale_rd_syncs=%u maxage=%u "
		 "stale_fr=%u stale_box=%u pc=%u stale_rd_t=%u\n",
		 c[1] - p[1], c[0] - p[0], c[2] - p[2], c[3] - p[3], c[4] - p[4], mx,
		 c[5] - p[5], c[6] - p[6], c[7] - p[7], c[8] - p[8]);
	for (int i = 0; i < 9; i++) p[i] = c[i];
	SysPrintf("%s", s_da_line);
}
void wiiu_drsaud_repeat(void)
{
	if (gx2_drsaud_on() && s_da_line[0]) SysPrintf("%s", s_da_line);
}
void wiiu_drtight_print(void)
{
	static unsigned p[20];
	static unsigned long long pb, pt, pl;
	unsigned long long cb = s_dt_build_tb, ct = s_dt_tsync_tb, cl = s_dt_lsync_tb;
	unsigned c[20] = { s_dt_syncs, s_dt_rearm, s_dt_rows, s_dt_cells_t,
			   s_dt_cells_l, s_dt_poison, s_dt_pt,
			   s_dt_pb, s_dt_pg, s_dt_psyncs, s_dt_fbq_rects,
			   s_dt_fbq_out, s_dt_tsyncs, s_dt_tbuilds, s_dt_stale_patch,
			   s_dt_tentries, s_dt_tails, s_dt_lb, s_dt_l0forced, s_dt_stsyncs };
	SysPrintf("[drtight] on=%d syncs=%u rearm=%u rows_checked=%u "
		  "cells_tight=%u cells_loose=%u poison=%u "
		  "shrink=%d patch_tight=%u patch_box=%u patch_gap=%u patch_syncs=%u "
		  "fbq_rects=%u fbq_out=%u tsyncs=%u tbuilds=%u stale_patch=%u tentries=%u tails=%u lb=%u l0forced=%u stsyncs=%u build_us=%llu tsync_us=%llu lsync_us=%llu\n",
		  gx2_drtight_on(), c[0] - p[0], c[1] - p[1], c[2] - p[2],
		  c[3] - p[3], c[4] - p[4], c[5] - p[5],
		  gx2_drshrink_on(), c[6] - p[6], c[7] - p[7], c[8] - p[8],
		  c[9] - p[9], c[10] - p[10], c[11] - p[11], c[12] - p[12], c[13] - p[13], c[14] - p[14],
		  c[15] - p[15], c[16] - p[16], c[17] - p[17], c[18] - p[18], c[19] - p[19],
		  wiiu_tb_us(cb - pb), wiiu_tb_us(ct - pt), wiiu_tb_us(cl - pl));
	pb = cb; pt = ct; pl = cl;
	for (int i = 0; i < 20; i++) p[i] = c[i];
	wiiu_drsaud_print();
}
static void gx2_dt_classify(const uint8_t *dr, const uint8_t *src, int a, int b, int y)
{
	const int wpw = (VRAM_W / 4) / 32, band = y >> 2;
	const uint32_t *fm = fb_sampmap + band * wpw, *tm = dr_tight + band * wpw;
	for (int cx = a >> 2; cx <= (b - 1) >> 2; cx++) {
		int lo = cx * 4 > a ? cx * 4 : a, hi = cx * 4 + 4 < b ? cx * 4 + 4 : b;
		if (!memcmp(dr + (size_t)lo * 2, src + (size_t)lo * 2, (size_t)(hi - lo) * 2))
			continue;
		unsigned nb = (unsigned)(hi - lo) * 2;
		if (tm[cx >> 5] & (1u << (cx & 31))) s_dt_pt += nb;
		else if (fm[cx >> 5] & (1u << (cx & 31))) s_dt_pb += nb;
		else s_dt_pg += nb;
	}
}
static uint32_t s_ad_srow[(VRAM_H / 4) * ((VRAM_W / 4) / 32)];
static uint64_t s_ad_done[VRAM_H / 64];
static unsigned s_ad_nexam, s_ad_nst, s_ad_nfr;
static int s_ad_pc_pending;
static void gx2_dr_audit_begin(void)
{
	memset(s_ad_srow, 0, sizeof s_ad_srow);
	memset(s_ad_done, 0, sizeof s_ad_done);
	s_ad_nexam = s_ad_nst = s_ad_nfr = 0;
	s_ad_pc_pending = gx2_drsaudpc_on() && ((s_da_syncs + 1) & 63) == 0;
}
static void gx2_dr_audit_row(int y, const uint8_t *d, uint32_t drow, const uint16_t *vram, const uint8_t *vbounce,
			     int by0, int by1, const uint64_t *fr, const uint16_t *ox0, const uint16_t *ox1)
{
	const int wpw = (VRAM_W / 4) / 32;
	const uint32_t *mrow = s_aud_map + (size_t)(y >> 2) * wpw;
	s_ad_done[y >> 6] |= 1ull << (y & 63);
	uint32_t any = 0;
	for (int w = 0; w < wpw; w++) any |= mrow[w];
	if (!any) return;
	uint16_t *dr = (uint16_t *)(d + (size_t)y * drow);
	const uint16_t *vr = (vbounce && y >= by0 && y < by1) ?
		(const uint16_t *)(vbounce + (size_t)(y - by0) * VRAM_W * 2) :
		vram + (size_t)y * VRAM_W;
	const uint16_t *pr = vram_prev + (size_t)y * VRAM_W;
	const int wx1 = ox1[y], wx0 = wx1 ? ox0[y] : 0;
	const int fr_y = (int)((fr[y >> 6] >> (y & 63)) & 1);
	uint16_t *inj = NULL;
	if (s_ad_pc_pending && !fr_y) {
		for (int x = 0; x < VRAM_W && !inj; x++)
			if (((mrow[x >> 7] >> ((x >> 2) & 31)) & 1) && !(x >= wx0 && x < wx1))
				inj = dr + x;
		if (inj) { *inj ^= 1; s_ad_pc_pending = 0; s_da_pcn++; }
	}
	uint32_t tmp[(VRAM_W / 4) / 32] = { 0 };
	unsigned n = drt_aud_row(dr, vr, pr, wx0, wx1, mrow, wpw, tmp, &s_ad_nexam);
	if (inj) *inj ^= 1;
	if (fr_y) s_ad_nfr += n;
	else {
		s_ad_nst += n;
		uint32_t *srow = s_ad_srow + (size_t)(y >> 2) * wpw;
		for (int w = 0; w < wpw; w++) srow[w] |= tmp[w];
	}
}
static void gx2_dr_audit_end(const uint8_t *d, uint32_t drow, const uint16_t *vram, const uint8_t *vbounce,
			     int by0, int by1, const uint64_t *fr, const uint16_t *ox0, const uint16_t *ox1, int use_t)
{
	const int wpw = (VRAM_W / 4) / 32;
	unsigned nbox = 0, mx = 0;
	uint8_t *age = s_aud_age[pend_buf];
	for (int b = 0; b < VRAM_H / 4; b++) {
		const uint32_t *mrow = s_aud_map + (size_t)b * wpw, *frow = fb_sampmap + (size_t)b * wpw;
		uint32_t any = 0;
		for (int w = 0; w < wpw; w++) {
			any |= mrow[w];
			nbox += (unsigned)__builtin_popcount(frow[w] & ~mrow[w]);
		}
		if (!any) continue;
		for (int y = b * 4; y < b * 4 + 4; y++)
			if (!((s_ad_done[y >> 6] >> (y & 63)) & 1))
				gx2_dr_audit_row(y, d, drow, vram, vbounce, by0, by1, fr, ox0, ox1);
		unsigned a = drt_aud_age(age + (size_t)b * wpw * 32, mrow, s_ad_srow + (size_t)b * wpw, wpw);
		if (a > mx) mx = a;
	}
	s_da_syncs++;
	if (use_t) s_da_pht++;
	s_da_cells += s_ad_nexam;
	s_da_stale += s_ad_nst;
	if (use_t) s_da_stale_t += s_ad_nst;
	if (s_ad_nst) s_da_stale_syncs++;
	s_da_fr += s_ad_nfr;
	s_da_box += nbox;
	if (mx > s_da_maxage) s_da_maxage = mx;
}
static int s_dt_last_use_t;
static int gx2_nodraud = -1;
static void gx2_dt_settle_band(int band, const uint32_t *cand, int ccnt, int tsync, int was_set)
{
	const int wpw = (VRAM_W / 4) / 32;
	uint32_t cov[(VRAM_W / 4) / 32], loose[(VRAM_W / 4) / 32] = { 0 };
	for (int w = 0; w < wpw; w++) cov[w] = ccnt == 4 ? cand[w] : 0;
	if (tsync) {
		int lx0, lx1;
		if (drt_band_extent(fb_sampmap, wpw, band, &lx0, &lx1)) {
			drt_cells_or(loose, wpw, lx0 >> 2, 0, lx1 >> 2, 1);
			dt_stale_any[pend_buf] = 1;
		}
	}
	uint32_t *sw = dt_stale[pend_buf] + (size_t)band * wpw;
	drt_band_settle(sw, loose, cov, wpw, tsync);
	uint32_t now = 0;
	for (int w = 0; w < wpw; w++) now |= sw[w];
	dt_stale_nb[pend_buf] += (now != 0) - (was_set != 0);
}
static void gx2_dr_sync_body(void);
static void gx2_dr_sync(void)
{
	s_dt_last_use_t = 0;
	unsigned long long t0 = wiiu_tb_now();
	gx2_dr_sync_body();
	unsigned long long dt = wiiu_tb_now() - t0;
	if (s_dt_last_use_t) s_dt_tsync_tb += dt; else s_dt_lsync_tb += dt;
	if (gx2wtl_on) gx2wtl_drs_tb += dt;
}
static void gx2_dr_sync_body(void)
{
	GT_GUARD();
	dr_sync_pending = 0;
	if (!pend_vram)
		return;
	GX2Surface *sf = &g_vram[pend_buf].surface;
	if (!sf->image)
		return;
	{
	    static int s_drfast_poll = 0;
	    if (gx2_drfast < 0 || --s_drfast_poll <= 0) {
		    extern int wiiu_cfg_has(const char *);
		    gx2_drfast = wiiu_cfg_has("gx2drfast");
		    s_drfast_poll = 64;
	    }
	}
	const int fast = gx2_drfast;
	if (gx2_nomrghash < 0) gx2_nomrghash = 0;
	if (gx2_nodraud < 0) gx2_nodraud = 0;
	unsigned long long t0 = wiiu_tb_now();
	const uint16_t *vram = pend_vram;
	uint32_t drow = sf->pitch * 2;
	uint8_t *d = (uint8_t *)sf->image;
	int seed = pend_seed; pend_seed = 0;
	if (seed) {
		memcpy(vram_prev, vram, sizeof(vram_prev));
	}

	static uint16_t wri_x0[VRAM_H], wri_x1[VRAM_H];
	static uint64_t rd[8], fr[8];
	memset(wri_x1, 0, sizeof wri_x1);
	static int fp0[128], fp1[128];
	for (int i = 0; i < 8; i++) {
		rd[i] = gv_foreign[pend_buf][i];
		fr[i] = rd[i];
		gv_foreign[pend_buf][i] = 0;
		if (seed) rd[i] = fr[i] = ~0ull;
	}
	for (int i = 0; i < 128; i++) {
		fp0[i] = s_fp0[pend_buf][i]; fp1[i] = s_fp1[pend_buf][i];
		s_fp0[pend_buf][i] = VRAM_W; s_fp1[pend_buf][i] = 0;
	}
	static uint16_t bx0[VRAM_H / 4], bx1[VRAM_H / 4];
	const int tight = gx2_drtight_on();
	const unsigned upl_seq = s_upl_seq;
	if (upl_seq != s_upl_seen[pend_buf]) {
		s_upl_seen[pend_buf] = upl_seq;
		s_mrg_burst[pend_buf] = 16;
	}
	const int use_t = tight && dr_tight_fresh && !seed && s_ph[pend_buf] == DRT_PH_T;
	s_dt_last_use_t = use_t;
	const int mark_stale = use_t && !gx2_drtnostale_on();
	int dt_cls = 0;
	unsigned long long _s0 = wiiu_tb_now();
	if (!fast) {
		const int wpw = (VRAM_W / 4) / 32;
		const uint32_t *smp = use_t ? dr_tight : fb_sampmap;
		const int cls = use_t && gx2_drtcls_on() && ((s_dt_syncs + 1) & 3) == 0;
		unsigned cells_u = 0, cells_l = 0, cells_t = 0;
		for (int b = 0; b < VRAM_H / 4; b++) {
			int x0, x1;
			cells_u += (unsigned)drt_band_extent(smp, wpw, b, &x0, &x1);
			if (x1 > x0) {
				rd[b >> 4] |= 0xfull << ((b & 15) * 4);
				bx0[b] = (uint16_t)x0;
				bx1[b] = (uint16_t)x1;
			} else
				bx0[b] = bx1[b] = 0;
			if (cls) {
				int lx0, lx1;
				cells_t += (unsigned)drt_band_extent(dr_tight, wpw, b, &lx0, &lx1);
				cells_l += (unsigned)drt_band_extent(fb_sampmap, wpw, b, &lx0, &lx1);
			}
		}
		s_dt_syncs++;
		dt_cls = cls;
		if (dt_cls) s_dt_psyncs++;
		if (use_t) s_dt_tsyncs++;
		if (cls) { s_dt_cells_t += cells_t; s_dt_cells_l += cells_l; }
		else if (!tight) s_dt_cells_l += cells_u;
	}

	for (int o = 0; o < rep_nops; o++) {
		const GX2Op *op = &rep_ops[o];
		if (op->kind != 1 && op->kind != 2) continue;
		if (op->kind == 2) {
			int s0 = op->sy < 0 ? 0 : op->sy;
			int s1 = op->sy + op->bh;
			if (s1 > VRAM_H) s1 = VRAM_H;
			for (int y = s0; y < s1; y++) {
				rd[y >> 6] |= 1ull << (y & 63);
				fr[y >> 6] |= 1ull << (y & 63);
			}
		}
		int y0 = op->by < 0 ? 0 : op->by;
		int y1 = op->by + op->bh;
		if (y1 > VRAM_H) y1 = VRAM_H;
		int x0 = op->bx < 0 ? 0 : op->bx;
		int x1 = op->bx + op->bw;
		if (x1 > VRAM_W) x1 = VRAM_W;
		if (x1 <= x0) continue;
		for (int y = y0; y < y1; y++) {
			if (!wri_x1[y]) {
				wri_x0[y] = (uint16_t)x0;
				wri_x1[y] = (uint16_t)x1;
			} else {
				if (x0 < wri_x0[y]) wri_x0[y] = (uint16_t)x0;
				if (x1 > wri_x1[y]) wri_x1[y] = (uint16_t)x1;
			}
		}
	}

	for (int b = 0; b < 2; b++)
		for (int y = 0; y < VRAM_H; y++) {
			if (!wri_x1[y]) continue;
			if (!wro_x1[b][y]) {
				wro_x0[b][y] = wri_x0[y];
				wro_x1[b][y] = wri_x1[y];
			} else {
				if (wri_x0[y] < wro_x0[b][y])
					wro_x0[b][y] = wri_x0[y];
				if (wri_x1[y] > wro_x1[b][y])
					wro_x1[b][y] = wri_x1[y];
			}
		}
	uint16_t *ox0 = wro_x0[pend_buf], *ox1 = wro_x1[pend_buf];
	wiiu_gx2dr_scan += wiiu_tb_us(wiiu_tb_now() - _s0);

	static int s_nodrbounce = -1;
	if (s_nodrbounce < 0) {
		s_nodrbounce = 1;
	}
	s_drmrgfull = 0;
	uint8_t *vbounce = NULL;
	int by0 = 0, by1 = 0;
	if (OSGetCodegenCore() != 0 && !s_nodrbounce &&
	    (((uintptr_t)vram & 3) == 0)) {
		for (int y = 0; y < VRAM_H; y++) {
			int r = (int)((rd[y >> 6] >> (y & 63)) & 1);
			if ((!r || fast) && !ox1[y]) continue;
			if (by1 == 0) by0 = y;
			by1 = y + 1;
		}
		size_t vneed = (size_t)(by1 - by0) * VRAM_W * 2;
		vbounce = (vneed > 0 && vneed <= vr_bounce_sz) ? vr_bounce : NULL;
		if (vbounce) {
			unsigned long long _d0 = wiiu_tb_now();
			DCFlushRange(
				(uint8_t *)vram + (size_t)by0 * VRAM_W * 2, vneed);
			DMAETimeStamp _vts = DMAECopyMem(
				vbounce,
				(const uint8_t *)vram + (size_t)by0 * VRAM_W * 2,
				vneed >> 2, DMAE_SWAP_NONE);
			DMAEWaitDone(_vts);
			DCInvalidateRange(vbounce, vneed);
			wiiu_gx2dr_pre += wiiu_tb_us(wiiu_tb_now() - _d0);
		}
	}

	unsigned long long nrows = 0, nbytes = 0, ncopy = 0, ncmid = 0, nunrec = 0;
	static int s_midnc = -1;
	if (s_midnc < 0) {
		s_midnc = 1;
	}
	const int mid_nc = s_midnc;
	const int dz = wiiu_gx2gpu_dcbz();
	const int wpw_s = (VRAM_W / 4) / 32;
	uint32_t cand[(VRAM_W / 4) / 32] = { 0 };
	int ccnt = 0;
	const int dt_tsync = mark_stale && !fast;
	const int dt_settle = !fast && (dt_tsync || dt_stale_any[pend_buf]);
	const int drtcls = gx2_drtcls_on();
	if (!fast && dt_stale_any[pend_buf]) s_dt_stsyncs++;
	const int aud_sync = s_aud_fresh && !fast;
	if (aud_sync) gx2_dr_audit_begin();
	int band_stale = 0;
	for (int y = 0; y < VRAM_H; y++) {
		if ((y & 3) == 0) {
			if (dt_settle && y && (dt_tsync || (ccnt == 4 && band_stale)))
				gx2_dt_settle_band((y >> 2) - 1, cand, ccnt, dt_tsync, band_stale);
			ccnt = 0;
			band_stale = 0;
			if (dt_stale_any[pend_buf] && !fast) {
				const uint32_t *bw = dt_stale[pend_buf] + (size_t)(y >> 2) * wpw_s;
				uint32_t o = 0;
				for (int w = 0; w < wpw_s; w++) o |= bw[w];
				band_stale = o != 0;
			}
			for (int w = 0; w < wpw_s; w++) cand[w] = ~0u;
		}
		int r = (int)((rd[y >> 6] >> (y & 63)) & 1);
		int wx0 = ox1[y] ? ox0[y] : 0;
		int wx1 = ox1[y];
		if ((!r || fast) && !wx1) continue;
		uint8_t *dr = d + (size_t)y * drow;
		int skip_mid = 0;
		const uint8_t *vr = vbounce ?
			vbounce + (size_t)(y - by0) * VRAM_W * 2 :
			(const uint8_t *)vram + (size_t)y * VRAM_W * 2;
		uint8_t *pr = (uint8_t *)vram_prev + (size_t)y * VRAM_W * 2;
		{
			int m0 = bx0[y >> 2], m1 = bx1[y >> 2];
			int fr_y = (int)((fr[y >> 6] >> (y & 63)) & 1);
			int band_hit = 0;
			if (fast) {
				m0 = wx0;
				m1 = wx1;
			} else {
				int i4 = y >> 2;
				int bxc = (!s_bx0_p[pend_buf][i4] ||
					   m0 < s_bx0_p[pend_buf][i4] - 1 ||
					   m1 > s_bx1_p[pend_buf][i4]);
				if (!s_bx0_p[pend_buf][i4] ||
				    m0 + 1 < s_bx0_p[pend_buf][i4])
					s_bx0_p[pend_buf][i4] = m0 + 1;
				if (m1 > s_bx1_p[pend_buf][i4])
					s_bx1_p[pend_buf][i4] = m1;
				int chk = seed || bxc || s_drmrgfull ||
					s_mrg_burst[pend_buf] > 0 ||
					((y & 63) == (s_mrg_band[pend_buf] & 63));
				if (!chk && band_stale &&
				    m1 > m0 &&
				    drt_row_any_set(dt_stale[pend_buf] + (size_t)i4 * ((VRAM_W / 4) / 32),
						    m0 >> 2, (m1 + 3) >> 2)) {
					chk = 1;
					s_dt_l0forced++;
				}
				band_hit = !fast &&
					((y & 63) == (s_mrg_band[pend_buf] & 63));
				if (!chk) {
					m0 = VRAM_W;
					m1 = 0;
				}
				if (fr_y) {
					int fl = fp0[i4], fh = fp1[i4];
					if (fh <= fl) {
						fl = 0;
						fh = VRAM_W;
					}
					if (fl < m0) m0 = fl;
					if (fh > m1) m1 = fh;
				}
				if (m1 <= m0) {
					m0 = wx0;
					m1 = wx1;
				} else {
					wiiu_gx2dr_mrg++;
					s_dt_rows++;
					if (fr_y) wiiu_gx2dr_fr++;
				}
			}
			int l1 = wx0 < m1 ? wx0 : m1;
			int r0 = wx1 > m0 ? wx1 : m0;
			int segs[3][2] = { {m0, l1}, {wx0, wx1},
					   {r0, m1} };
			if (dt_settle && (dt_tsync || band_stale)) {
				uint32_t rm[(VRAM_W / 4) / 32];
				drt_cover_mask(rm, wpw_s, segs, 3);
				for (int w = 0; w < wpw_s; w++) cand[w] &= rm[w];
				ccnt++;
			}
			int skip_mrg = 0;
			uint64_t _mx = 0, _mh = 0;
			if (!fast && !gx2_nomrghash) {
				_mx = (uint64_t)m0 | ((uint64_t)l1 << 11) |
				      ((uint64_t)r0 << 22) | ((uint64_t)m1 << 33);
				if (mh_ext[pend_buf][y] == _mx) {
					const uint16_t *vw = (const uint16_t *)vr;
					unsigned long long _h0 = wiiu_tb_now();
					_mh = vseg_hash(vw + m0,
						l1 > m0 ? l1 - m0 : 0,
						vw + r0,
						m1 > r0 ? m1 - r0 : 0);
					wiiu_gx2dr_hash +=
						wiiu_tb_us(wiiu_tb_now() - _h0);
					if (fr_y)
						wiiu_gx2dr_frkb +=
							(l1 > m0 ? l1 - m0 : 0) +
							(m1 > r0 ? m1 - r0 : 0);
					skip_mrg = _mh == mh_hash[pend_buf][y];
				}
			}
			uint64_t _wx = (uint64_t)wx0 | ((uint64_t)wx1 << 11);
			if (wx1 > wx0 && !seed && !gx2_nomrghash &&
			    !((mid_dirty[pend_buf][y >> 6] >> (y & 63)) & 1) &&
			    wro_ext[pend_buf][y] == _wx) {
				const uint16_t *vw = (const uint16_t *)vr;
				unsigned long long _h0 = wiiu_tb_now();
				skip_mid = vseg_hash(vw + wx0, wx1 - wx0,
						     NULL, 0) ==
					   wro_hash[pend_buf][y];
				wiiu_gx2dr_hash +=
					wiiu_tb_us(wiiu_tb_now() - _h0);
			}
			int aud_skip = skip_mrg || skip_mid;
			if (band_hit && !gx2_nodraud)
				skip_mrg = skip_mid = 0;
			for (int s = 0; s < 3; s++) {
				int a = segs[s][0], b = segs[s][1];
				if (a >= b || (s != 1 && skip_mrg) ||
				    (s == 1 && skip_mid)) continue;
				const uint8_t *src = (s == 1) ? pr : vr;
				size_t sl = (size_t)(b - a) * 2;
				unsigned long long _c0 = wiiu_tb_now();
				int _forced = s == 1 && mid_nc &&
					((mid_dirty[pend_buf][y >> 6] >>
					  (y & 63)) & 1);
				int _df = seed || _forced ||
					vseg_cmp(dr + (size_t)a * 2,
					     src + (size_t)a * 2, sl);
				wiiu_gx2dr_cmp += wiiu_tb_us(wiiu_tb_now() - _c0);
				_c0 = wiiu_tb_now();
				if (_df) {
					if (dt_cls && s != 1 && !fr_y)
						gx2_dt_classify(dr, src, a, b, y);
					int stale_only = drtcls && s != 1 && !fr_y && !seed && dt_stale_any[pend_buf] &&
						!drt_patch_nonstale((const uint16_t *)dr, (const uint16_t *)src, a, b,
								    dt_stale[pend_buf] + (size_t)(y >> 2) * wpw_s);
					if (dz)
						dcbz_range(dr + (size_t)a * 2,
							   dr + (size_t)b * 2);
					memcpy(dr + (size_t)a * 2,
					       src + (size_t)a * 2, sl);
					ncopy += sl;
					if (s == 1) ncmid += sl;
					else if (!fr_y) {
						if (stale_only) s_dt_stale_patch++;
						nunrec += sl;
					}
					if (band_hit && aud_skip && !_forced) {
						wiiu_gx2dr_mm += sl;
						static unsigned s_mml;
						if ((++s_mml & 0x3ff) == 1)
							SysPrintf("[drmm] hash-sealed dr "
								"drift found: b%d y%d s%d %uB\n",
								pend_buf, y, s, (unsigned)sl);
					}
					gv_dirty_rows_b(pend_buf, y, y + 1);
				}
				wiiu_gx2dr_cpy += wiiu_tb_us(wiiu_tb_now() - _c0);
				nbytes += sl;
			}
			if (!fast && !skip_mrg && !gx2_nomrghash &&
			    (l1 > m0 || m1 > r0)) {
				const uint16_t *vw = (const uint16_t *)vr;
				unsigned long long _h0 = wiiu_tb_now();
				mh_ext[pend_buf][y] = _mx;
				mh_hash[pend_buf][y] = vseg_hash(vw + m0,
					l1 > m0 ? l1 - m0 : 0, vw + r0,
					m1 > r0 ? m1 - r0 : 0);
				wiiu_gx2dr_hash +=
					wiiu_tb_us(wiiu_tb_now() - _h0);
			}
			if (!skip_mid && !gx2_nomrghash) {
				const uint16_t *vw = (const uint16_t *)vr;
				unsigned long long _h0 = wiiu_tb_now();
				wro_ext[pend_buf][y] = _wx;
				wro_hash[pend_buf][y] =
					vseg_hash(vw + wx0, wx1 - wx0, NULL, 0);
				wiiu_gx2dr_hash +=
					wiiu_tb_us(wiiu_tb_now() - _h0);
			}
			nrows++;
		}
		if (aud_sync)
			gx2_dr_audit_row(y, d, drow, vram, vbounce, by0, by1, fr, ox0, ox1);
		if (wx1 > wx0 && !skip_mid) {
			unsigned long long _c0 = wiiu_tb_now();
			memcpy(pr + (size_t)wx0 * 2, vr + (size_t)wx0 * 2,
			       (size_t)(wx1 - wx0) * 2);
			wiiu_gx2dr_cpy += wiiu_tb_us(wiiu_tb_now() - _c0);
			ncmid += (size_t)(wx1 - wx0) * 2;
		}
	}
	if (dt_settle && (dt_tsync || (ccnt == 4 && band_stale)))
		gx2_dt_settle_band(VRAM_H / 4 - 1, cand, ccnt, dt_tsync, band_stale);
	if (dt_settle) dt_stale_any[pend_buf] = dt_stale_nb[pend_buf] != 0;
	if (nunrec) s_dt_rearm++;
	{
		struct drt_ph ps = { s_ph[pend_buf], s_mrg_burst[pend_buf], s_tt[pend_buf], s_lrun[pend_buf] };
		if (gx2wtl_on) {
			int rk = !tight ? 1 : use_t ? 0 : ps.ph == DRT_PH_T ? (seed ? 3 : 2) : seed ? 4 : ps.b > 0 ? 5 : 6;
			s_dtr[rk][nunrec != 0]++;
		}
		if (!tight) {
			if (nunrec) ps.b = DRT_BURST;
			else if (ps.b > 0) ps.b--;
			ps.ph = DRT_PH_L; ps.tt = ps.lrun = 0;
		} else if (use_t) {
			drt_ph_step(&ps, DRT_K_T, nunrec != 0);
			if (ps.ph == DRT_PH_L) {
				s_dt_tails++;
				if (!mark_stale) ps.b = 0;
			}
		} else if (ps.ph == DRT_PH_T) {
			if (nunrec) ps.b = DRT_BURST;
		} else {
			const int kind = drt_ph_kind(&ps, seed);
			if (kind == DRT_K_LB) s_dt_lb++;
			drt_ph_step(&ps, kind, nunrec != 0);
			if (ps.ph == DRT_PH_T) s_dt_tentries++;
		}
		s_ph[pend_buf] = ps.ph; s_mrg_burst[pend_buf] = ps.b;
		s_tt[pend_buf] = ps.tt; s_lrun[pend_buf] = ps.lrun;
	}
	if (aud_sync)
		gx2_dr_audit_end(d, drow, vram, vbounce, by0, by1, fr, ox0, ox1, use_t);
	if (use_t && !fast && dt_stale_any[pend_buf] && gx2_drpoison_on()) {
		const int wpw = (VRAM_W / 4) / 32;
		unsigned np = 0;
		for (int y = 0; y < VRAM_H; y++) {
			if ((fr[y >> 6] >> (y & 63)) & 1) continue;
			const uint32_t *tm = dt_stale[pend_buf] + (y >> 2) * wpw;
			uint16_t *dw = (uint16_t *)(d + (size_t)y * drow);
			const uint16_t *vw = (const uint16_t *)vram + (size_t)y * VRAM_W;
			int w0 = ox1[y] ? ox0[y] : 0, w1 = ox1[y], hit = 0;
			for (int cx = 0; cx < VRAM_W / 4; cx++) {
				if (!((tm[cx >> 5] >> (cx & 31)) & 1)) continue;
				for (int x = cx * 4; x < cx * 4 + 4; x++) {
					if (x >= w0 && x < w1) continue;
					dw[x] = (uint16_t)((vw[x] & 0x8000) | 0x7c1f);
					np++;
					hit = 1;
				}
			}
			if (hit) mh_ext[pend_buf][y] = 0;
		}
		s_dt_poison += np;
	}
	memset(ox1, 0, sizeof wro_x1[0]);
	memset(mid_dirty[pend_buf], 0, sizeof mid_dirty[0]);
	s_mrg_band[pend_buf]++;
	g_vram_touch(sf);
	wiiu_gx2dr_rows += nrows;
	wiiu_gx2dr_kb += nbytes >> 10;
	wiiu_gx2dr_cp += ncopy >> 10;
	wiiu_gx2dr_mid += ncmid >> 10;
	uint64_t dus = wiiu_tb_us(wiiu_tb_now() - t0);
	wiiu_gx2vram_us += dus;
	wiiu_gx2dr_tot += dus;
	wiiu_gx2vscan_us += dus;
}

static int s_grn_pt[3], s_grn_stg[2];
static int sw_armed;
static int sw_stage_check(int x0, int y0, int x1, int y1, const uint16_t *src, int sstride);
static int sw_gpu_stage(int x0, int y0, int x1, int y1, const uint16_t *src, int sstride);

static void g_vram_stage_src(int x0, int y0, int x1, int y1,
			     const uint16_t *src, int sstride)
{
	GX2Surface *sf = &g_vram[rep_sel].surface;
	uint8_t *d = (uint8_t *)sf->image;
	uint32_t drow = sf->pitch * 2;
	if (!d) return;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > VRAM_W) x1 = VRAM_W;
	if (y1 > VRAM_H) y1 = VRAM_H;
	if (x1 <= x0 || y1 <= y0) return;
	if (sw_armed && sw_stage_check(x0, y0, x1, y1, src, sstride) == 2 &&
	    sw_gpu_stage(x0, y0, x1, y1, src, sstride))
		goto staged_book;
	if (we_marshal()) { cq_hit(x0, y0, x1, y1);
		we_stage(d + (size_t)y0 * drow + x0 * 2, src + (size_t)y0 * sstride + x0,
			 drow, sstride * 2, (x1 - x0) * 2, y1 - y0);
	} else if (OSGetCodegenCore() != 0 &&
		 (((uintptr_t)d & 3) == 0) && (drow & 3) == 0 &&
		 (((uintptr_t)src & 3) == 0) && (sstride & 1) == 0 &&
		 (x0 & 1) == 0 && ((x1 - x0) & 1) == 0) {
		size_t wbytes = (size_t)(x1 - x0) * 2;
		wiiu_gx2st_dmae += wbytes * (y1 - y0);
		if ((size_t)sstride * 2 > wbytes + 64)
			for (int y = y0; y < y1; y++)
				DCFlushRange((void *)(src +
					(size_t)y * sstride + x0), wbytes);
		else
			DCFlushRange((void *)(src + (size_t)y0 * sstride + x0),
				     (size_t)(y1 - y0 - 1) * sstride * 2 + wbytes);
		DCFlushRange(d + (size_t)y0 * drow + (size_t)x0 * 2,
			     (size_t)(y1 - y0 - 1) * drow + wbytes);
		DMAETimeStamp ts = 0;
		int inflight = 0;
		for (int y = y0; y < y1; y++) {
			ts = DMAECopyMem(d + (size_t)y * drow + (size_t)x0 * 2,
					 src + (size_t)y * sstride + x0,
					 wbytes >> 2, DMAE_SWAP_NONE);
			if (++inflight >= 32) {
				DMAEWaitDone(ts);
				inflight = 0;
			}
		}
		DMAEWaitDone(ts);
		DCInvalidateRange(d + (size_t)y0 * drow + (size_t)x0 * 2,
				  (size_t)(y1 - y0 - 1) * drow + wbytes);
	} else {
		wiiu_gx2st_cpu += (size_t)(x1 - x0) * 2 * (y1 - y0);
		for (int y = y0; y < y1; y++)
			memcpy(d + y * drow + x0 * 2,
			       src + y * sstride + x0, (x1 - x0) * 2);
	}
staged_book:
	for (int y = y0; y < y1; y++) {
		uint32_t *row = fb_stpmap + y * (VRAM_W >> 5);
		int w0 = x0 >> 5, w1 = (x1 - 1) >> 5;
		uint32_t m0 = 0xffffffffu << (x0 & 31);
		uint32_t m1 = 0xffffffffu >> (31 - ((x1 - 1) & 31));
		if (w0 == w1)
			row[w0] |= m0 & m1;
		else {
			row[w0] |= m0;
			for (int w = w0 + 1; w < w1; w++)
				row[w] = 0xffffffffu;
			row[w1] |= m1;
		}
	}
	mf_dirty(x0, y0, x1, y1);
	for (int y = y0; y < y1; y++)
		mid_dirty[rep_sel][y >> 6] |= 1ull << (y & 63);
	gv_dirty_rows(y0, y1);
	gv_foreign_mark(x0, y0, x1, y1);
	g_vram_touch(sf);
}
static void g_vram_stage(int x0, int y0, int x1, int y1) {
	extern unsigned short *psxVuw;
	g_vram_stage_src(x0, y0, x1, y1,
			 (const uint16_t *)rep_vram, VRAM_W);
}

static unsigned long long s_mkstage_us;
static int s_mkd;

static void mq(int x0, int y0, int x1, int y1)
{
	GT_GUARD();
	opsc_dirty();
	vovr_fresh_clr(x0, y0, x1, y1);
	extern unsigned short *psxVuw;
	const uint8_t *nv; int nv_st;
	if (mk_stage_off) {
		nv = (const uint8_t *)g_vram[rep_sel].surface.image;
		nv_st = g_vram[rep_sel].surface.pitch;
	} else if (mk_snap) {
		nv = (const uint8_t *)mk_snap; nv_st = mk_snap_st;
	} else {
		nv = (const uint8_t *)rep_vram; nv_st = VRAM_W;
	}
	if (x0 < mk_ux0) mk_ux0 = x0;
	if (y0 < mk_uy0) mk_uy0 = y0;
	if (x1 > mk_ux1) mk_ux1 = x1;
	if (y1 > mk_uy1) mk_uy1 = y1;
	static int mkf_min = 256;
	static int mkfc_wthr = -1;
	if (mkfc_wthr < 0) {
		mkfc_wthr = 4096;
		SysPrintf("[mkb] copy-dst fill quad threshold in worker capture %d px\n", mkfc_wthr);
	}
	static int mkfc_off = -1;
	if (mkfc_off < 0) {
		mkfc_off = 0; SysPrintf("[mkb] copy-dst fill quad on (>=1024 px)\n");
	}
	int fq = (gx2_mkfill_eff() &&
		  (int64_t)(x1 - x0) * (y1 - y0) >=
		  (mk_stage_off ? ((mkfc_off || cq_pts || (we_marshal() && cq_n >= CQ_MAX)) ? ((int64_t)1 << 40) : (we_marshal() ? mkfc_wthr : 1024))
		   : mkf_min));
	if (fq) goto staged;
	{ static int rev = -1;
	  if (rev < 0) rev = 0;
	  int yd = rev ? -1 : 1, ys = rev ? y1 - 1 : y0;
	  static int pt_old = -1;
	  if (pt_old < 0) { pt_old = 0; SysPrintf("[mkb] point emit: hoisted + dcbz\n"); }
	  if (!pt_old) {
	  const float p0 = 2.0f / VRAM_W, p1 = -2.0f / VRAM_H;
	  const float p3 = 1.0f - (float)o_vyshift * (2.0f / VRAM_H);
	  const float p9lo = (float)((gx2_hshift << 6) | 0), p9hi = (float)((gx2_hshift << 6) | 16);
	  const float fx0 = (float)x0 + 0.5f;
	  if (wiiu_gx2gpu_dcbz()) {
		long n = (long)(x1 - x0) * (y1 - y0);
		int va = o_mk_v, vb = (long)o_mk_v + n < GX2_MK_END ? o_mk_v + (int)n : GX2_MK_END;
		if (va < vb) {
			dcbz_range(rep_xy + va * 2, rep_xy + vb * 2);
			dcbz_range(rep_uv + va * 2, rep_uv + vb * 2);
			dcbz_range(rep_col + va, rep_col + vb);
			dcbz_range(PRMB(m_prm, 12) + va * 12, PRMB(m_prm, 12) + vb * 12);
		}
	  }
	  for (int yi = 0; yi < y1 - y0; yi++) {
		int y = ys + yi * yd;
		const float fy = (float)y + 0.5f;
		const uint8_t *row = nv + y * nv_st * 2;
		float fx = fx0;
		for (int x = x0; x < x1; x++, fx += 1.0f) {
			uint16_t w = (uint16_t)(row[x * 2] | (row[x * 2 + 1] << 8));
			if ((w & 0x7fff) == 0x07e0)
				s_grn_pt[mk_stage_off ? 2 :
					 (nv == (const uint8_t *)rep_vram)
					 ? 0 : 1]++;
			if (o_mk_v >= GX2_MK_END) {
				marker_batch_draw();
				if (!mk_wrap())
					return;
				o_mk_v = rep_nv; o_mk_i = rep_ni;
				mk_i0 = -1;
				mk_ux0 = x0; mk_uy0 = y0;
				mk_ux1 = x1; mk_uy1 = y1;
				if (o_mk_v >= GX2_MK_END)
					return;
			}
			int v = o_mk_v;
			if (mk_i0 < 0) { mk_i0 = v; mk_v0b = v; }
			float *xy = rep_xy + v * 2, *uv = rep_uv + v * 2;
			xy[0] = fx; xy[1] = fy;
			uv[0] = uv[1] = 0.0f;
			rep_col[v] = (GX2VertColor){
				(uint8_t)((w & 31) << 3),
				(uint8_t)(((w >> 5) & 31) << 3),
				(uint8_t)(((w >> 10) & 31) << 3), 255};
			float *p = PRMB(m_prm, 12) + v * 12;
			p[0] = p0; p[1] = p1; p[2] = -1.0f; p[3] = p3;
			p[4] = p[5] = p[6] = p[7] = 0.0f;
			p[8] = 0.0f;
			p[9] = (w & 0x8000) ? p9hi : p9lo;
			o_mk_v++;
			mk_i1 = o_mk_v;
			mk_px++;
		}
	  }
	  } else {
	  for (int yi = 0; yi < y1 - y0; yi++) {
		int y = ys + yi * yd;
		for (int x = x0; x < x1; x++) {
			uint16_t w = (uint16_t)(nv[y * nv_st * 2 + x * 2]
				| (nv[y * nv_st * 2 + x * 2 + 1] << 8));
			if ((w & 0x7fff) == 0x07e0)
				s_grn_pt[mk_stage_off ? 2 :
					 (nv == (const uint8_t *)rep_vram)
					 ? 0 : 1]++;
			if (o_mk_v >= GX2_MK_END) {
				marker_batch_draw();
				if (!mk_wrap())
					return;
				o_mk_v = rep_nv; o_mk_i = rep_ni;
				mk_i0 = -1;
				mk_ux0 = x0; mk_uy0 = y0;
				mk_ux1 = x1; mk_uy1 = y1;
				if (o_mk_v >= GX2_MK_END)
					return;
			}
			int v = o_mk_v;
			if (mk_i0 < 0) { mk_i0 = v; mk_v0b = v; }
			float *xy = rep_xy + v * 2, *uv = rep_uv + v * 2;
			xy[0] = x + 0.5f; xy[1] = y + 0.5f;
			uv[0] = uv[1] = 0.0f;
			rep_col[v] = (GX2VertColor){
				(uint8_t)((w & 31) << 3),
				(uint8_t)(((w >> 5) & 31) << 3),
				(uint8_t)(((w >> 10) & 31) << 3), 255};
			float *p = PRMB(m_prm, 12) + v * 12;
			p[0] = 2.0f / VRAM_W; p[1] = -2.0f / VRAM_H;
			p[2] = -1.0f;
			p[3] = 1.0f - (float)o_vyshift * (2.0f / VRAM_H);
			p[4] = p[5] = p[6] = p[7] = 0.0f;
			p[8] = 0.0f;
			p[9] = (float)(((gx2_hshift << 6) | (gx2_vshift << 17)) | ((w >> 11) & 16));
			o_mk_v++; mk_i1 = o_mk_v;
			mk_px++;
		}
	  }
	  }
	}
staged:
	if (!mk_stage_off) {
		unsigned long long _s0 = s_mkd > 0 ? wiiu_tb_now() : 0;
		if (mk_snap)
			g_vram_stage_src(x0, y0, x1, y1,
					 mk_snap, mk_snap_st);
		else
			g_vram_stage(x0, y0, x1, y1);
		if (s_mkd > 0)
			s_mkstage_us += wiiu_tb_us(wiiu_tb_now() - _s0);
	}
	if (fq) {
		marker_batch_draw();
		if (mk_reserve()) {
			int v = o_mk_v;
			float *xy = rep_xy + v * 2, *uv = rep_uv + v * 2;
			xy[0]=x0; xy[1]=y1;  xy[2]=x1; xy[3]=y1;
			xy[4]=x1; xy[5]=y0;
			xy[6]=x0; xy[7]=y1;  xy[8]=x1; xy[9]=y0;
			xy[10]=x0; xy[11]=y0;
			for (int k = 0; k < 6; k++) {
				uv[k*2+0] = xy[k*2+0] / 256.0f;
				uv[k*2+1] = xy[k*2+1] / 256.0f;
				rep_col[v + k] = (GX2VertColor){128,128,128,255};
				float *p = PRMB(m_prm, 12) + (v + k) * 12;
				p[0] = 2.0f / VRAM_W; p[1] = -2.0f / VRAM_H;
				p[2] = -1.0f;
				p[3] = 1.0f - (float)o_vyshift * (2.0f / VRAM_H);
				p[4] = p[5] = p[6] = p[7] = 0.0f;
				p[8] = 512.0f; p[9] = (float)((gx2_hshift << 6) | (gx2_vshift << 17));
			}
			o_mk_v += 6; o_mk_i += 6;
			attr_flush_inv(
				rep_xy + v * 2, 6 * 8);
			attr_flush_inv(
				rep_uv + v * 2, 6 * 8);
			attr_flush_inv(
				rep_col + v, 6 * sizeof(GX2VertColor));
			attr_flush_inv(
				PRMB(m_prm, 12) + v * 12, 6 * 48);
			set_op_state();
			GX2SetAttribBuffer(3, PRMSZ(m_prm, 12), 48, PRMB(m_prm, 12));
			set_blend(0, 1);
			{
				int sx = x0, sy = y0 + o_vyshift,
				    sw = x1 - x0, sh = y1 - y0;
				if (sx < 0) { sw += sx; sx = 0; }
				if (sy < 0) { sh += sy; sy = 0; }
				if (sx + sw > VRAM_W) sw = VRAM_W - sx;
				if (sy + sh > VRAM_H) sh = VRAM_H - sy;
				if (sw < 0) sw = 0;
				if (sh < 0) sh = 0;
				GX2SetScissor((uint32_t)(sx * gx2_hires),
					(uint32_t)(sy * gx2_vres),
					(uint32_t)(sw * gx2_hires),
					(uint32_t)(sh * gx2_vres));
				mf_dirty(sx, sy, sx + sw, sy + sh);
			}
			GX2SetColorBuffer(k1_req ? OP_RT1() : &o_mirror, GX2_RENDER_TARGET_1);
			if (k1_req) GX2SetPixelShader(o_psk1);
			rts_wrect(0, x0, y0, x1, y1, xy, 6);
			V1S_DECL_DRAW(GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, v, 1));
			if (k1_req) { GX2SetPixelShader(o_ps); s_ps_cur = o_ps; }
			GX2SetAttribBuffer(3, PRMSZ(o_prm, 50), 200,
				PRMB(o_prm, 50));
			GX2SetColorBuffer(OP_RT1(), GX2_RENDER_TARGET_1);
			o_ndraws++;
			if (mk_stage_off) {
				sw_add(x0, y0, x1, y1); mkfc_n++;
				if (we_marshal()) cq_add(x0, y0, x1, y1);
			}
			if (k1_req) { k1_drew = 1; k1_n++; k1_px += (unsigned long long)(x1 - x0) * (y1 - y0); }
			mk_px += (int64_t)(x1 - x0) * (y1 - y0);
		} }
	if (x0 < mk_ux0) mk_ux0 = x0; if (y0 < mk_uy0) mk_uy0 = y0;
	if (x1 > mk_ux1) mk_ux1 = x1;
	if (y1 > mk_uy1) mk_uy1 = y1;
}

static void mfq(int x0, int y0, int x1, int y1)
{
	int v = o_mk_v;
	float *xy = rep_xy + v * 2, *uv = rep_uv + v * 2;
	if (mk_i0 < 0) { mk_i0 = o_mk_i; mk_v0b = v; }
	xy[0]=x0; xy[1]=y1;  xy[2]=x1; xy[3]=y1;  xy[4]=x1;  xy[5]=y0;
	xy[6]=x0; xy[7]=y1;  xy[8]=x1; xy[9]=y0;  xy[10]=x0; xy[11]=y0;
	for (int k = 0; k < 6; k++) {
		uv[k*2+0] = xy[k*2+0] / 256.0f;
		uv[k*2+1] = xy[k*2+1] / 256.0f;
		rep_col[v + k] = (GX2VertColor){128, 128, 128, 255};
		float *p = PRMB(m_prm, 12) + (v + k) * 12;
		p[0] = 2.0f / VRAM_W; p[1] = -2.0f / VRAM_H;
		p[2] = -1.0f;
		p[3] = 1.0f;
		p[4] = p[5] = p[6] = p[7] = 0.0f;
		p[8] = 64.0f; p[9] = (float)((gx2_hshift << 6) | (gx2_vshift << 17));
		p[10] = (float)o_vyshift;
	}
	o_mk_v += 6; o_mk_i += 6;
	mk_i1 = o_mk_i;
}

static void ovr_flush(void);
static void ovr_flush(void)
{
	GT_GUARD();
	opsc_dirty();
	if (gx2_ovrcpu > 0) {
		if (o_ovr_cpu_y1 >= o_ovr_cpu_y0) {
			tex_inv_rows(o_vovr_t.surface.image,
				o_vovr_t.surface.imageSize,
				o_vovr_t.surface.pitch * 4,
				o_ovr_cpu_y0, o_ovr_cpu_y1 + 1);
			g_vram_touch(&o_vovr_t.surface);
			o_ovr_fl++;
			o_ovr_cpu_y0 = OVR_H * gx2_vres;
			o_ovr_cpu_y1 = -1;
		}
		return;
	}
	if (!o_ovr_n) return;
	attr_flush_inv_xk(
		ovr_xy[rep_sel], o_ovr_n, 8);
	attr_flush_inv_xk(
		ovr_col[rep_sel], o_ovr_n, sizeof(GX2VertColor));
	float *sp = ovr_prm[rep_sel] + OVR_MAX * 12;
	sp[0] = 2.0f / VRAM_W; sp[1] = -2.0f / OVR_H;
	sp[2] = -1.0f; sp[3] = 1.0f;
	sp[4] = sp[5] = sp[6] = sp[7] = 0.0f;
	sp[8] = 128.0f; sp[9] = (float)((gx2_hshift << 6) | (gx2_vshift << 17));
	attr_flush_inv( sp, 48);
	int mk_was = mskp_on; mskp_rt(0);
	GX2SetColorBuffer(&o_vovr, GX2_RENDER_TARGET_0);
	GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires, OVR_H * gx2_vres,
		0.0f, 1.0f);
	set_op_state();
	GX2SetPixelTexture(rep_tex(), 3);
	static const float ovr_uv0[2] = { 0.0f, 0.0f };
	GX2SetAttribBuffer(0, sizeof(ovr_xy[0]), 8, ovr_xy[rep_sel]);
	GX2SetAttribBuffer(1, sizeof(ovr_uv0), 0, (void *)ovr_uv0);
	GX2SetAttribBuffer(2, sizeof(ovr_col[0]), sizeof(GX2VertColor),
		ovr_col[rep_sel]);
	GX2SetAttribBuffer(3, 48, 0, ovr_prm[rep_sel] + OVR_MAX * 12);
	set_blend(0, 1);
	GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
	GX2SetScissor(0, 0, VRAM_W * gx2_hires, OVR_H * gx2_vres);
	park_rt1();
	if (rts_track && o_ovr_n > 0) {
		int px0 = VRAM_W, px1 = -1, py0 = VRAM_H, py1 = -1;
		for (int i = 0; i < o_ovr_n; i++) {
			int px = (int)ovr_xy[rep_sel][i * 2], py = (int)ovr_xy[rep_sel][i * 2 + 1];
			py = py < 512 ? py - o_vyshift : py - 512;
			if (px < px0) px0 = px; if (px > px1) px1 = px;
			if (py < py0) py0 = py; if (py > py1) py1 = py;
		}
		rts_wrect(4, px0, py0, px1 + 1, py1 + 1, NULL, 0);
	}
	V1S_DECL_DRAW(GX2DrawEx(GX2_PRIMITIVE_MODE_POINTS, o_ovr_n, 0, 1));
	if (gx2_nopoke <= 0)
		GX2DrawDone();
	{
		int oy0 = OVR_H, oy1 = -1;
		for (int i = 0; i < o_ovr_n; i++) {
			int py = (int)ovr_xy[rep_sel][i * 2 + 1];
			if (py < oy0) oy0 = py;
			if (py > oy1) oy1 = py;
		}
		tex_inv_rows(o_vovr_t.surface.image,
			o_vovr_t.surface.imageSize,
			o_vovr_t.surface.pitch * 4,
			oy0 - gx2_vres, oy1 + gx2_vres + 1);
	}
	g_vram_touch(&o_vovr_t.surface);
	GX2SetColorBuffer(OP_RT1(), GX2_RENDER_TARGET_1);
	o_ndraws++; o_ovr_fl++;
	o_ovr_n = 0;
	GX2SetColorBuffer(&o_fb, GX2_RENDER_TARGET_0);
	mskp_rt(mk_was);
	GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires, VRAM_H * gx2_vres,
		0.0f, 1.0f);
	set_op_state();
}

static void ovr_clear_rows(int y0, int y1)
{
	GT_GUARD();
	if (o_ovr_n || o_ovr_cpu_y1 >= o_ovr_cpu_y0) ovr_flush();
	if (y0 < 0) y0 = 0;
	if (y1 > OVR_H) y1 = OVR_H;
	if (y1 <= y0) return;
	static const float qx[6] = { 0, 0, VRAM_W, 0, VRAM_W, VRAM_W };
	float qy[6] = { (float)y0, (float)y1, (float)y1,
			(float)y0, (float)y1, (float)y0 };
	for (int i = 0; i < 6; i++) {
		ovr_xy[rep_sel][i * 2]     = qx[i];
		ovr_xy[rep_sel][i * 2 + 1] = qy[i];
		ovr_uv[rep_sel][i * 2] = ovr_uv[rep_sel][i * 2 + 1] = 0.0f;
		ovr_col[rep_sel][i] = (GX2VertColor){ 0, 0, 0, 0 };
		float *p = ovr_prm[rep_sel] + i * 12;
		p[0] = 2.0f / VRAM_W; p[1] = -2.0f / OVR_H;
		p[2] = -1.0f; p[3] = 1.0f;
		p[4] = p[5] = p[6] = p[7] = 0.0f;
		p[8] = 128.0f; p[9] = 0.0f;
	}
	attr_flush_inv(
		ovr_xy[rep_sel], 6 * 8);
	attr_flush_inv(
		ovr_uv[rep_sel], 6 * 8);
	attr_flush_inv(
		ovr_col[rep_sel], 6 * sizeof(GX2VertColor));
	attr_flush_inv(
		ovr_prm[rep_sel], 6 * 48);
	int mk_was = mskp_on; mskp_rt(0);
	GX2SetColorBuffer(&o_vovr, GX2_RENDER_TARGET_0);
	GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires, OVR_H * gx2_vres,
		0.0f, 1.0f);
	set_op_state();
	GX2SetPixelTexture(rep_tex(), 3);
	GX2SetAttribBuffer(0, sizeof(ovr_xy[0]), 8, ovr_xy[rep_sel]);
	GX2SetAttribBuffer(1, sizeof(ovr_uv[0]), 8, ovr_uv[rep_sel]);
	GX2SetAttribBuffer(2, sizeof(ovr_col[0]), sizeof(GX2VertColor),
		ovr_col[rep_sel]);
	GX2SetAttribBuffer(3, sizeof(ovr_prm[0]), 48, ovr_prm[rep_sel]);
	set_blend(0, 1);
	GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
	GX2SetScissor(0, 0, VRAM_W * gx2_hires, OVR_H * gx2_vres);
	park_rt1();
	rts_wrect_ovr(6, y0, y1, ovr_xy[rep_sel], 6);
	V1S_DECL_DRAW(GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1));
	if (gx2_nopoke <= 0)
		GX2DrawDone();
	GX2SetColorBuffer(OP_RT1(), GX2_RENDER_TARGET_1);
	o_ndraws++;
	GX2SetColorBuffer(&o_fb, GX2_RENDER_TARGET_0);
	mskp_rt(mk_was);
	GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires, VRAM_H * gx2_vres,
		0.0f, 1.0f);
	set_op_state();
}
static void ovr_clear(void)
{
	ovr_clear_rows(0, OVR_H);
	{ extern int wiiu_gx2w_pending(void);
	  if (!we_marshal() && !wiiu_gx2w_pending()) v1s_zero(); }
	memset(fb_ovrmark, 0, sizeof(fb_ovrmark));
	{ extern int wiiu_gx2w_pending(void);
	  if (!we_marshal() && !wiiu_gx2w_pending()) ovl_zero(&ovr_r2m); }
}

static void marker_batch_draw(void)
{
	GT_GUARD();
	opsc_dirty();
	if (mk_i0 < 0 || mk_i0 == mk_i1)
		return;
	if (o_mk_v <= mk_v0b || o_mk_v > GX2_MK_END) {
		static int s_mkdrop;
		if (s_mkdrop++ < 8)
			SysPrintf("[gx2gpu] marker batch dropped: cursor moved "
				"(mkv=%d v0b=%d sel=%d/%d)\n", o_mk_v, mk_v0b,
				rep_sel, gx2_bufsel);
		mk_i0 = -1;
		mk_ux0 = mk_uy0 = 1 << 20; mk_ux1 = mk_uy1 = -1;
		return;
	}
	attr_flush_inv_xk(
		rep_xy + mk_v0b * 2, (o_mk_v - mk_v0b), 8);
	attr_flush_inv_xk(
		rep_uv + mk_v0b * 2, (o_mk_v - mk_v0b), 8);
	attr_flush_inv_xk(
		rep_col + mk_v0b, (o_mk_v - mk_v0b), sizeof(GX2VertColor));
	attr_flush_inv_xk(
		PRMB(m_prm, 12) + mk_v0b * 12, (o_mk_v - mk_v0b), 48);
	set_op_state();
	GX2SetAttribBuffer(3, PRMSZ(m_prm, 12), 48, PRMB(m_prm, 12));
	set_blend(0, 1);
	{
		int sx = mk_ux0, sy = mk_uy0 + o_vyshift,
		    sw = mk_ux1 - mk_ux0, sh = mk_uy1 - mk_uy0;
		if (sx < 0) { sw += sx; sx = 0; }
		if (sy < 0) { sh += sy; sy = 0; }
		if (sx + sw > VRAM_W) sw = VRAM_W - sx;
		if (sy + sh > VRAM_H) sh = VRAM_H - sy;
		if (sw < 0) sw = 0;
		if (sh < 0) sh = 0;
		GX2SetScissor((uint32_t)(sx * gx2_hires),
			(uint32_t)(sy * gx2_vres),
			(uint32_t)(sw * gx2_hires), (uint32_t)(sh * gx2_vres));
		mf_dirty(sx, sy, sx + sw, sy + sh);
	}
	GX2SetColorBuffer(&o_mirror, GX2_RENDER_TARGET_1);
	wiiu_gx2_ctx_drain();
	rts_wrect(1, mk_ux0, mk_uy0, mk_ux1, mk_uy1, rep_xy + mk_v0b * 2, o_mk_v - mk_v0b);
	GX2DrawEx(GX2_PRIMITIVE_MODE_POINTS, o_mk_v - mk_v0b,
		mk_v0b, 1);
	GX2SetAttribBuffer(3, PRMSZ(o_prm, 50), 200, PRMB(o_prm, 50)); GX2SetColorBuffer(OP_RT1(), GX2_RENDER_TARGET_1);
	o_ndraws++;
	o_mk_blits++;
	mk_i0 = -1;
	mk_ux0 = mk_uy0 = 1 << 20; mk_ux1 = mk_uy1 = -1;
}

static void marker_sync_rect(int mx, int my, int mw, int mh, int all,
			     const uint16_t *cov, int cov_h,
			     const GX2Op *mop)
{
	extern unsigned short *psxVuw;
	unsigned long long _ms1 = 0, _ms2 = 0;
	const uint16_t *nv = (const uint16_t *)rep_vram;
	int nv_st = VRAM_W;
	int cmy = my;
	if (mx < 0) { mw += mx; mx = 0; }
	if (my < 0) { mh += my; my = 0; }
	if (mx + mw > VRAM_W) mw = VRAM_W - mx;
	if (my + mh > VRAM_H) mh = VRAM_H - my;
	if (mw <= 0 || mh <= 0)
		return;
	mk_snap = NULL;
	if (mop && mop->cpy_off >= 0) {
		const int crow = (mop->mflags & GX2_MK_FILLROW) != 0;
		nv = rep_snap + gx2_fr_off(mop->cpy_off, mx, my, mw, crow);
		nv_st = gx2_fr_stride(mw, crow);
		mk_snap = nv;
		mk_snap_st = nv_st;
	}
	if (gx2_nopoke <= 0)
		GX2DrawDone();
	if (!mk_reserve()) goto done;
	mk_sx = mx; mk_sy = my; mk_sw = mw; mk_sh = mh;
	if (all) {
		k1_drew = 0;
		k1_req = k1_gate(mx, my, mx + mw, my + mh);
		mq(mx, my, mx + mw, my + mh);
		k1_req = 0;
	} else if (cov) {
		int rx0 = -1, rx1 = -1, ry0 = -1;
		for (int r = 0; r < cov_h; r++) {
			int y = cmy + r;
			int x0 = cov[r * 2], x1 = cov[r * 2 + 1];
			if (y < my || y >= my + mh)
				continue;
			if (x0 < mx) x0 = mx;
			if (x1 > mx + mw) x1 = mx + mw;
			if (x0 < x1) {
				if (po_on()) {
					const uint16_t *nr = nv + y * nv_st, *sr = vram_sync + y * VRAM_W;
					int sx0 = -1, sx1 = -1;
					for (int x = x0; x < x1; x++) {
						int bt = po_test(y, x);
						if (po_cnt) { po_n_reads++; if (bt && nr[x] == sr[x]) po_n_forced++; }
						if (nr[x] != sr[x] || bt) {
							if (sx0 < 0) sx0 = x;
							sx1 = x + 1;
						}
					}
					x0 = sx0; x1 = sx1;
				} else {
					if (po_cnt) { const uint16_t *nr = nv + y * nv_st, *sr = vram_sync + y * VRAM_W;
					for (int x = x0; x < x1; x++) { po_n_reads++; if (po_test(y, x) && nr[x] == sr[x]) po_n_oldeq++; } }
				gx2_cov_row_emit(nv + y * nv_st,
						 vram_sync + y * VRAM_W,
						 x0, x1, &x0, &x1);
				}
			}
			if (x0 < 0 || x0 >= x1) {
				if (ry0 >= 0) {
					if (mk_reserve()) mq(rx0, ry0, rx1, y);
					ry0 = -1;
				}
				continue;
			}
			if (ry0 >= 0 && rx0 == x0 && rx1 == x1)
				continue;
			if (ry0 >= 0) {
				if (!mk_reserve()) goto flushed;
				mq(rx0, ry0, rx1, y);
			}
			rx0 = x0; rx1 = x1; ry0 = y;
		}
		if (ry0 >= 0) {
			if (mk_reserve()) mq(rx0, ry0, rx1, my + mh);
		}
	} else {
		int rx0 = -1, rx1 = -1, ry0 = -1;
		for (int y = my; y < my + mh; y++) {
			const uint16_t *nr = nv + y * nv_st + mx;
			uint16_t *sr = vram_sync + y * VRAM_W + mx;
			int x0 = -1, x1 = -1;
			const int pb = po_on();
			for (int x = 0; x < mw; x++) {
				int bt = (pb || po_cnt) ? po_test(y, mx + x) : 0;
				if (po_cnt) { po_n_reads++; if (bt && nr[x] == sr[x]) { if (pb) po_n_forced++; else po_n_oldeq++; } }
				if (nr[x] != sr[x] || (pb && bt)) {
					if (x0 < 0) x0 = x;
					x1 = x + 1;
				}
			}
			if (x0 < 0) {
				if (ry0 >= 0) {
					if (mk_reserve()) mq(rx0, ry0, rx1, y);
					ry0 = -1;
				}
				continue;
			}
			x0 += mx; x1 += mx;
			if (ry0 >= 0 && rx0 == x0 && rx1 == x1)
				continue;
			if (ry0 >= 0) {
				if (!mk_reserve()) goto flushed;
				mq(rx0, ry0, rx1, y);
			}
			rx0 = x0; rx1 = x1; ry0 = y;
		}
		if (ry0 >= 0) {
			if (mk_reserve()) mq(rx0, ry0, rx1, my + mh);
		}
	}
flushed:
	_ms1 = s_mkd > 0 ? wiiu_tb_now() : 0;
	if (!s_mk_defer)
		marker_batch_draw();
	_ms2 = s_mkd > 0 ? wiiu_tb_now() : 0;
done:
	if (cov && !all) {
		if (mk_snap) {
			for (int r = 0; r < cov_h; r++) {
				int y = cmy + r;
				if (y < my || y >= my + mh)
					continue;
				int x0 = cov[r * 2], x1 = cov[r * 2 + 1];
				if (x0 < mx) x0 = mx;
				if (x1 > mx + mw) x1 = mx + mw;
				for (int x = x0; x < x1; x++)
					vram_sync[y * VRAM_W + x] =
						nv[y * nv_st + x];
				if (x0 < x1) po_span(y, x0, x1, 0);
			}
		} else {
			gx2_cov_resync(nv, vram_sync, cov, cov_h,
				       VRAM_W, cmy, mx, my, mw, mh);
			for (int r = 0; r < cov_h; r++) {
				int y = cmy + r;
				if (y < my || y >= my + mh) continue;
				int x0 = cov[r * 2], x1 = cov[r * 2 + 1];
				if (x0 < mx) x0 = mx;
				if (x1 > mx + mw) x1 = mx + mw;
				if (x0 < x1) po_span(y, x0, x1, 0);
			}
		}
	} else {
		int dz = wiiu_gx2gpu_dcbz();
		for (int y = my; y < my + mh; y++) {
			uint16_t *dr = vram_sync + y * VRAM_W + mx;
			if (dz)
				dcbz_range(dr, dr + mw);
			memcpy(dr, nv + y * nv_st + mx, mw * 2);
			po_span(y, mx, mx + mw, 0);
		}
	}
	mk_snap = NULL;
}

static int po_x0, po_y0, po_x1, po_y1;
static void sync_poison_rect(int x0, int y0, int x1, int y1)
{
	extern unsigned short *psxVuw;
	const uint16_t *nv = (const uint16_t *)rep_vram;
	if (x0 < po_x0) x0 = po_x0;
	if (y0 < po_y0) y0 = po_y0;
	if (x1 > po_x1) x1 = po_x1;
	if (y1 > po_y1) y1 = po_y1;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > VRAM_W) x1 = VRAM_W;
	if (y1 > VRAM_H) y1 = VRAM_H;
	if (x0 < x1 && (po_on() || po_cnt)) { po_rect(x0, y0, x1, y1, 1);
		if (po_cnt) po_n_set += (unsigned long long)(x1 - x0) * (y1 > y0 ? y1 - y0 : 0); }
	if (po_on()) return;
	for (int y = y0; y < y1; y++) {
		uint16_t *sr = vram_sync + y * VRAM_W + x0;
		const uint16_t *nr = nv + y * VRAM_W + x0;
		int n = x1 - x0;
		while (n > 0 && ((uintptr_t)sr & 3)) {
			*sr++ = *nr++ ^ 0xffff;
			n--;
		}
		uint32_t *sr4 = (uint32_t *)sr;
		const uint32_t *nr4 = (const uint32_t *)nr;
		while (n >= 2) {
			*sr4++ = *nr4++ ^ ~0u;
			n -= 2;
		}
		sr = (uint16_t *)sr4;
		nr = (const uint16_t *)nr4;
		while (n > 0) {
			*sr++ = *nr++ ^ 0xffff;
			n--;
		}
	}
}

static int stage_init(void)
{
	if (rt_keep(&o_stage_t, &o_stage, VRAM_W * gx2_hires,
		    VRAM_H * gx2_vres + fb_xrow()))
		return 0;
	memset(&o_stage_t, 0, sizeof o_stage_t);
	memset(&o_stage, 0, sizeof o_stage);
	o_stage_t.surface.width = VRAM_W * gx2_hires;
	o_stage_t.surface.height = VRAM_H * gx2_vres + fb_xrow();
	o_stage_t.surface.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
	o_stage_t.surface.depth = 1;
	o_stage_t.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
	o_stage_t.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
	o_stage_t.surface.mipLevels = 1;
	o_stage_t.surface.use = GX2_SURFACE_USE_TEXTURE |
		GX2_SURFACE_USE_COLOR_BUFFER;
	o_stage_t.viewNumMips = 1;
	o_stage_t.viewNumSlices = 1;
	o_stage_t.compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G,
		GX2_SQ_SEL_B, GX2_SQ_SEL_A);
	GX2CalcSurfaceSizeAndAlignment(&o_stage_t.surface);
	GX2InitTextureRegs(&o_stage_t);
	o_stage.surface = o_stage_t.surface;
	o_stage.viewNumSlices = 1;
	GX2InitColorBufferRegs(&o_stage);
	if (!rt_create(&o_stage_t.surface,
		gx2_rt_mem2 |
		GX2R_RESOURCE_BIND_TEXTURE |
		GX2R_RESOURCE_BIND_COLOR_BUFFER |
		GX2R_RESOURCE_USAGE_GPU_WRITE |
		GX2R_RESOURCE_USAGE_GPU_READ, RP_STG)) {
		SysPrintf("[gx2gpu] vcopy stage surface alloc fail\n");
		return -1;
	}
	if (!GX2RCreateSurfaceUserMemory(&o_stage.surface,
		o_stage_t.surface.image, o_stage_t.surface.mipmaps,
		o_stage_t.surface.resourceFlags)) {
		GX2RDestroySurfaceEx(&o_stage_t.surface, 0);
		memset(&o_stage_t.surface, 0, sizeof o_stage_t.surface);
		SysPrintf("[gx2gpu] vcopy stage cbuf alloc fail\n");
		return -1;
	}
	return 0;
}

static int fb_x0 = -1, fb_y0, fb_x1, fb_y1;
static void fb_feedback_sync(int x0, int y0, int x1, int y1);

static void vram_copy_op(const GX2Op *op)
{
	GT_GUARD();
	extern unsigned short *psxVuw;
	int sx = op->sx, sy = op->sy;
	int dx = op->bx, dy = op->by, w = op->bw, h = op->bh;
	if (stage_init())
		return;
	if (dx < 0) { sx -= dx; w += dx; dx = 0; }
	if (dy < 0) { sy -= dy; h += dy; dy = 0; }
	if (dx + w > VRAM_W) w = VRAM_W - dx;
	if (dy + h > VRAM_H) h = VRAM_H - dy;
	if (sx < 0) { dx -= sx; w += sx; sx = 0; }
	if (sy < 0) { dy -= sy; h += sy; sy = 0; }
	if (sx + w > VRAM_W) w = VRAM_W - sx;
	if (sy + h > VRAM_H) h = VRAM_H - sy;
	if (w <= 0 || h <= 0)
		return;
	mf_dirty(dx, dy, dx + w, dy + h);

	if (gx2_vmark > 0 && op->cpy_off >= 0) {
		uint8_t *im = (uint8_t *)
			g_vram[rep_sel].surface.image;
		uint32_t dr = g_vram[rep_sel].surface.pitch * 2;
		const uint8_t *snap =
			(const uint8_t *)(rep_snap + op->cpy_off);
		if (im) {
			if (fb_x0 < 0 ||
			    sx >= fb_x1 || sx + w <= fb_x0 ||
			    sy >= fb_y1 || sy + h <= fb_y0) {
				if (we_marshal()) {
					cq_hit(dx, dy, dx + w, dy + h);
					we_stage(im + (size_t)dy * dr + dx * 2,
						 snap, dr, w * 2, w * 2, h);
				}
				else
					for (int r = 0; r < h; r++)
						memcpy(im + (dy + r) * dr + dx * 2,
						       snap + r * w * 2, w * 2);
			} else {
				int ix0 = sx > fb_x0 ? sx : fb_x0;
				int iy0 = sy > fb_y0 ? sy : fb_y0;
				int ix1 = sx + w < fb_x1 ? sx + w : fb_x1;
				int iy1 = sy + h < fb_y1 ? sy + h : fb_y1;
				int iw = ix1 - ix0;
				static uint8_t scratch[VRAM_W * VRAM_H * 2];
				const uint8_t *ovr = NULL;
				marker_batch_draw();
				fb_feedback_sync(ix0, iy0, ix1, iy1);
				if (ix0 <= fb_x0 && iy0 <= fb_y0 &&
				    ix1 >= fb_x1 && iy1 >= fb_y1)
					fb_x0 = -1;
				if (ix0 < dx + w && ix1 > dx &&
				    iy0 < dy + h && iy1 > dy) {
					for (int r = iy0; r < iy1; r++)
						memcpy(scratch +
						       (r - iy0) * iw * 2,
						       im + r * dr + ix0 * 2,
						       iw * 2);
					ovr = scratch;
				}
				if (we_marshal())
					cq_pts = 1;
				for (int r = 0; r < h; r++)
					memcpy(im + (dy + r) * dr + dx * 2,
					       snap + r * w * 2, w * 2);
				for (int r = iy0; r < iy1; r++)
					memcpy(im + (r + dy - sy) * dr +
					       (ix0 + dx - sx) * 2,
					       ovr ? ovr + (r - iy0) * iw * 2
						   : im + r * dr + ix0 * 2,
					       iw * 2);
			}
			gv_dirty_rows(dy, dy + h);
			gv_foreign_mark(dx, dy, dx + w, dy + h); g_vram_touch(&g_vram[rep_sel].surface);
		}
		if (mk_reserve()) {
			mk_sx = dx; mk_sy = dy; mk_sw = w; mk_sh = h;
			mk_stage_off = 1;
			mq(dx, dy, dx + w, dy + h);
			mk_stage_off = 0;
		}
		cq_pts = 0;
		marker_batch_draw();
		for (int y = dy; y < dy + h; y++) {
			memcpy(vram_sync + y * VRAM_W + dx,
			       rep_vram + y * VRAM_W + dx, w * 2);
			po_span(y, dx, dx + w, 0);
		}
		return;
	}

	{
		uint8_t *im = (uint8_t *)g_vram[rep_sel].surface.image;
		uint32_t dr = g_vram[rep_sel].surface.pitch * 2;
		if (im) {
			if (we_marshal()) {
				cq_hit(dx, dy, dx + w, dy + h);
				we_stage(im + (size_t)dy * dr + dx * 2,
					 im + (size_t)sy * dr + sx * 2,
					 dr, dr, w * 2, h);
			}
			else
				for (int y = 0; y < h; y++)
					memmove(im + (dy + y) * dr + dx * 2,
					        im + (sy + y) * dr + sx * 2, w * 2);
			gv_dirty_rows(dy, dy + h);
			gv_foreign_mark(dx, dy, dx + w, dy + h); g_vram_touch(&g_vram[rep_sel].surface);
		} }

	marker_sync_rect(sx, sy, w, h, 0, NULL, 0, NULL);

	GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER,
		o_fb.surface.image, o_fb.surface.imageSize);

	int mk_was = mskp_on; mskp_rt(0);
	GX2SetColorBuffer(&o_stage, GX2_RENDER_TARGET_0);
	blit_tex_quad(&o_stage, &o_fbt, p_ps,
		sx, sy, sx + w, sy + h, sx, sy, w, h);

	GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER,
		o_stage.surface.image, o_stage.surface.imageSize);

	GX2SetColorBuffer(&o_fb, GX2_RENDER_TARGET_0);
	blit_tex_quad(&o_fb, &o_stage_t, p_ps,
		dx, dy, dx + w, dy + h, sx, sy, w, h);
	if (x10_rt2()) {
		GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_COLOR_BUFFER |
			GX2_INVALIDATE_MODE_TEXTURE),
			o_stage.surface.image, o_stage.surface.imageSize);
		GX2SetColorBuffer(&o_stage, GX2_RENDER_TARGET_0);
		blit_tex_quad(&o_stage, &o_mask_t, p_ps,
			sx, sy, sx + w, sy + h, sx, sy, w, h);
		GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_COLOR_BUFFER |
			GX2_INVALIDATE_MODE_TEXTURE),
			o_stage.surface.image, o_stage.surface.imageSize);
		GX2SetColorBuffer(&o_mask, GX2_RENDER_TARGET_0);
		blit_tex_quad(&o_mask, &o_stage_t, p_ps,
			dx, dy, dx + w, dy + h, sx, sy, w, h);
		GX2Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_COLOR_BUFFER |
			GX2_INVALIDATE_MODE_TEXTURE),
			o_mask.surface.image, o_mask.surface.imageSize);
		GX2SetColorBuffer(&o_fb, GX2_RENDER_TARGET_0);
	}
	mskp_rt(mk_was);
	vovr_fresh_clr(dx, dy, dx + w, dy + h);

	for (int y = dy; y < dy + h; y++) {
		memcpy(vram_sync + y * VRAM_W + dx,
		       rep_vram + y * VRAM_W + dx, w * 2);
		po_span(y, dx, dx + w, 0);
	}
}

static int o_replayed; static int o_dump_armed = -1;
static int o_dump_done = 0;
static void gx2_cpu_invalidate(const void *addr, size_t size)
{
	uintptr_t a = (uintptr_t)addr & ~(uintptr_t)31;
	DCInvalidateRange((void *)a,
		(uint32_t)((((uintptr_t)addr - a) + size + 31) & ~(uintptr_t)31));
}

static void v1s_audit(void) { }


static int bfbp_act;
void bfbp_init_fwd(void) { }
static void bfbp_pre(const GX2Op *op, float bx0, float by0, float bx1, float by1) { }
static void bfbp_post(const GX2Op *op, int o0, int o1, int dstfb, unsigned mode, unsigned blcode) { }
static void bfbp_frame(int sx, int sy, int w, int h) { }

static int o_pr_armed;
static void o_probe(const GX2Op *op, int pass, int vend) { }

static int fb_syncs;

static void fb_feedback_sync(int x0, int y0, int x1, int y1)
{
	GT_GUARD();
	GX2Surface *gsf = &g_vram[rep_sel].surface;
	if (!gsf->image || !o_fb.surface.image)
		return;
	if (!fb_unsynced_any(x0, y0, x1, y1))
		return;
	if (we_marshal()) {
		wf_set(WF_FBREAD);
		return;
	}
	if (gx2_nopoke < 2) {
		if (!gx2_nodfrinv) sw_flush_attrs();
		GX2DrawDone();
	}
	const uint8_t *img = (const uint8_t *)o_fb.surface.image;
	uint32_t sp = o_fb.surface.pitch * o_fb_bpp;
	uint32_t dp = gsf->pitch * 2;
	int hx = (gx2_hires - 1) >> 1, hy = gx2_vres >> 1;
	gx2_cpu_invalidate(img + (size_t)y0 * gx2_vres * sp,
	    (size_t)(y1 - y0) * gx2_hires * sp);
	uint8_t *d = (uint8_t *)gsf->image;
	for (int y = y0; y < y1; y++) {
		const uint8_t *s = img + ((size_t)y * gx2_vres + hy) * sp +
			((size_t)x0 * gx2_hires + hx) * o_fb_bpp;
		uint8_t *dr = d + (size_t)y * dp + (size_t)x0 * 2;
		for (int x = x0; x < x1; x++, s += gx2_hires * o_fb_bpp, dr += 2) {
			uint16_t w = fb_word(s);
			if (fb_stpmap[(y * VRAM_W + x) >> 5] &
			    (1u << ((y * VRAM_W + x) & 31)))
				w |= (uint16_t)(dr[0] | (dr[1] << 8)) & 0x8000;
			dr[0] = (uint8_t)w; dr[1] = (uint8_t)(w >> 8);
		}
	}
	mf_dirty(x0, y0, x1, y1);
	fb_unsynced_clr(x0, y0, x1, y1);
	gv_dirty_rows(y0, y1);
	gv_foreign_mark(x0, y0, x1, y1);
	for (int y = y0; y < y1; y++)
		mid_dirty[rep_sel][y >> 6] |= 1ull << (y & 63);
	g_vram_touch(gsf);
	if (gx2_nopoke <= 0)
		GX2DrawDone();
	fb_syncs++;
}

int wiiu_gx2gpu_export_vram(void)
{
	GT_GUARD();
	extern unsigned char *psxVub;
	GX2Surface *gsf = &g_vram[rep_sel].surface;
	if (!o_fb.surface.image || !gsf->image || !psxVub)
		return 0;
	if (we_marshal())
		return 0;
	if (gx2_nopoke < 2)
		GX2DrawDone();
	const uint8_t *img = (const uint8_t *)o_fb.surface.image;
	uint32_t sp = o_fb.surface.pitch * o_fb_bpp;
	uint32_t gp = gsf->pitch * 2;
	const uint8_t *gv = (const uint8_t *)gsf->image;
	int hx = (gx2_hires - 1) >> 1, hy = gx2_vres >> 1;
	gx2_cpu_invalidate(img, o_fb.surface.imageSize);
	const int xt_on = gx2_drtight_on() && dt_stale_any[rep_sel];
	unsigned xt_kept = 0;
	for (int y = 0; y < VRAM_H; y++) {
		const uint32_t *xtm = dt_stale[rep_sel] + (y >> 2) * ((VRAM_W / 4) / 32);
		const int xt_row = xt_on &&
			!((gv_foreign[rep_sel][y >> 6] >> (y & 63)) & 1ull);
		const uint8_t *s = img + ((size_t)y * gx2_vres + hy) * sp +
			(size_t)hx * o_fb_bpp;
		const uint8_t *gwr = gv + (size_t)y * gp;
		uint8_t *dr = psxVub + (size_t)y * VRAM_W * 2;
		const uint32_t *um = fb_unsynced + y * (VRAM_W / 32);
		const uint32_t *sm = fb_stpmap + y * (VRAM_W / 32);
		for (int x = 0; x < VRAM_W; x++, s += gx2_hires * o_fb_bpp,
		     dr += 2, gwr += 2) {
			uint16_t w;
			if (um[x >> 5] & (1u << (x & 31))) {
				w = fb_word(s);
				if (sm[x >> 5] & (1u << (x & 31)))
					w |= (uint16_t)(gwr[0] |
						(gwr[1] << 8)) & 0x8000;
			} else if (xt_row &&
				   (xtm[x >> 7] & (1u << ((x >> 2) & 31)))) {
				xt_kept++;
				continue;
			} else {
				w = (uint16_t)(gwr[0] | (gwr[1] << 8));
			}
			dr[0] = (uint8_t)w; dr[1] = (uint8_t)(w >> 8);
		}
	}
	if (xt_on)
		SysPrintf("[drtight] export kept=%u\n", xt_kept);
	return 1;
}

#define SCALE_HOLD 30
void wiiu_gx2gpu_scale_policy(int disp_w, int disp_h)
{
	extern int wiiu_cfg_has(const char *);
	static int en = -1, tst, hold;
	if (en < 0) { en = 1; SysPrintf("[gx2gpu] scale by display mode on\n"); }
	int now = 0; if (gx2_menu_req) { int v = gx2_menu_req; gx2_menu_req = 0; if (v != gx2_hires_user) {
			SysPrintf("[gx2gpu] menu scale %d -> %d\n", gx2_hires_user, v);
			gx2_hires_menu = v; gx2_hires_user = v; now = 1;
		}
	}
	if ((!en && !now) || g_state <= 0 || disp_h <= 0) return;
	if (peraxis_on()) {
		int mw = tst ? PA_MAX_W / 2 : PA_MAX_W, mh = tst ? PA_MAX_H / 2 : PA_MAX_H;
		int tx = en ? pa_axis(disp_w, mw, gx2_hires_user) : gx2_hires_user;
		int ty = en ? pa_axis(disp_h, mh, gx2_hires_user) : gx2_hires_user;
		if (disp_w <= 0) tx = gx2_hires;
		if (tx == gx2_hires && ty == gx2_vres) { hold = 0; return; }
		if (!now && ++hold < SCALE_HOLD) return;
		hold = 0;
		{ extern int wiiu_gx2w_pending(void); extern void wiiu_gx2w_drain(void);
		  if (wiiu_gx2w_pending()) wiiu_gx2w_drain(); }
		unsigned long long t0 = wiiu_tb_now();
		int ox = gx2_hires, oy = gx2_vres;
		int ex = wiiu_gx2gpu_export_vram();
		wiiu_gx2_ctx_drain();
		GX2DrawDone();
		gpu_free_set("scale switch");
		gx2_force_x = tx == gx2_hires_user ? 0 : tx; gx2_force_y = ty == gx2_hires_user ? 0 : ty;
		g_state = 0;
		if (!wiiu_gx2gpu_ready()) {
			SysPrintf("[gx2gpu] scale x%dx%d -> x%dx%d FAILED at %dx%d: back\n", ox, oy, tx, ty, disp_w, disp_h);
			gx2_force_x = ox == gx2_hires_user ? 0 : ox; gx2_force_y = oy == gx2_hires_user ? 0 : oy;
			g_state = 0;
			if (!wiiu_gx2gpu_ready()) return;
			en = 0;
		}
		wiiu_gx2gpu_state_restored();
		SysPrintf("[gx2gpu] scale x%d wide x%d tall -> x%d wide x%d tall at display %dx%d (export=%d, %llu ms)\n",
			  ox, oy, gx2_hires, gx2_vres, disp_w, disp_h, ex, wiiu_tb_ms(wiiu_tb_now() - t0));
		return;
	}
	int target = gx2_hires_user;
	if (en && gx2_hires_user > 1) {
		int lim = tst ? gx2_hires_user >> 1 : 2;
		if (disp_h > 300 && gx2_hires_user > lim) target = lim;
	}
	if (target == gx2_vres) { hold = 0; return; }
	if (!now && ++hold < SCALE_HOLD) return;
	hold = 0;
	{ extern int wiiu_gx2w_pending(void); extern void wiiu_gx2w_drain(void);
	  if (wiiu_gx2w_pending()) wiiu_gx2w_drain(); }
	unsigned long long t0 = wiiu_tb_now();
	int old = gx2_hires;
	int ex = wiiu_gx2gpu_export_vram();
	wiiu_gx2_ctx_drain();
	GX2DrawDone();
	gpu_free_set("scale switch");
	gx2_scale_force = target == gx2_hires_user ? 0 : target;
	g_state = 0;
	if (!wiiu_gx2gpu_ready()) {
		SysPrintf("[gx2gpu] scale %d -> %d FAILED at display height %d: back to %d\n", old, target, disp_h, old);
		gx2_scale_force = old == gx2_hires_user ? 0 : old;
		g_state = 0;
		if (!wiiu_gx2gpu_ready()) return;
		en = 0;
	}
	wiiu_gx2gpu_state_restored();
	SysPrintf("[gx2gpu] scale %d -> %d at display height %d (export=%d, %llu ms)\n", old, gx2_hires, disp_h, ex,
		  wiiu_tb_ms(wiiu_tb_now() - t0));
}

static void mf_flush(int x0, int y0, int x1, int y1)
{
	GT_GUARD();
	opsc_dirty();
	if (mk_i0 < 0 || mk_i0 == mk_i1)
		return;
	attr_flush_inv_xk(
		rep_xy + mk_v0b * 2, (o_mk_v - mk_v0b), 8);
	attr_flush_inv_xk(
		rep_uv + mk_v0b * 2, (o_mk_v - mk_v0b), 8);
	attr_flush_inv_xk(
		rep_col + mk_v0b, (o_mk_v - mk_v0b), sizeof(GX2VertColor));
	attr_flush_inv_xk(
		PRMB(m_prm, 12) + mk_v0b * 12, (o_mk_v - mk_v0b), 48);
	set_op_state();
	GX2SetAttribBuffer(3, PRMSZ(m_prm, 12), 48, PRMB(m_prm, 12));
	set_blend(0, 1);
	GX2SetScissor((uint32_t)(x0 * gx2_hires),
		(uint32_t)(y0 * gx2_vres),
		(uint32_t)((x1 - x0) * gx2_hires),
		(uint32_t)((y1 - y0) * gx2_hires));
	rts_gsite = 1;
	GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, o_mk_v - mk_v0b,
		mk_v0b, 1);
	GX2SetAttribBuffer(3, PRMSZ(o_prm, 50), 200, PRMB(o_prm, 50));
	o_ndraws++;
	mk_i0 = -1;
}

static void fb_dstfb_sync(int x0, int y0, int x1, int y1)
{
	if (mk_i0 >= 0 && mk_ux1 > x0 && mk_ux0 < x1 &&
	    mk_uy1 > y0 && mk_uy0 < y1)
		marker_batch_draw();
	fb_syncs++;
}

static void fb_feedback_quad(int x0, int y0, int x1, int y1)
{
	GT_GUARD();
	opsc_dirty();
	GX2Surface *vsf = &o_vovr_t.surface;
	if (!vsf->image)
		return;
	if (!fbq_needed(x0, y0, x1, y1)) {
		fbq_skipped++;
		return;
	}
	fbq_fired++;
	s_dt_fbq_rects++;
	if (dr_tight_valid) {
		unsigned nout = drt_fbq_out_count(dr_tight, fb_unsynced, VRAM_W, VRAM_H,
						  x0, y0, x1, y1);
		s_dt_fbq_out += nout;
	}
	unsigned long long _q0 = wiiu_tb_now();
	ovr_flush();
	marker_batch_draw();
	if (!mk_reserve())
		return;
	int v = o_mk_v;
	float *xy = rep_xy + v * 2, *uv = rep_uv + v * 2;
	xy[0]=x0; xy[1]=y1;  xy[2]=x1; xy[3]=y1;
	xy[4]=x1; xy[5]=y0;
	xy[6]=x0; xy[7]=y1;  xy[8]=x1; xy[9]=y0;
	xy[10]=x0; xy[11]=y0;
	for (int k = 0; k < 6; k++) {
		uv[k*2+0] = xy[k*2+0] / 256.0f;
		uv[k*2+1] = xy[k*2+1] / 256.0f;
		rep_col[v + k] = (GX2VertColor){128, 128, 128, 255};
		float *p = PRMB(m_prm, 12) + (v + k) * 12;
		p[0] = 2.0f / VRAM_W; p[1] = -2.0f / OVR_H;
		p[2] = -1.0f;
		p[3] = 1.0f - 512.0f * (2.0f / OVR_H);
		p[4] = p[5] = p[6] = p[7] = 0.0f;
		p[8] = 256.0f; p[9] = (float)((gx2_hshift << 6) | (gx2_vshift << 17));
		p[10] = (float)o_vyshift;
	}
	o_mk_v += 6; o_mk_i += 6;
	attr_flush_inv(
		rep_xy + v * 2, 6 * 8);
	attr_flush_inv(
		rep_uv + v * 2, 6 * 8);
	attr_flush_inv(
		rep_col + v, 6 * sizeof(GX2VertColor));
	attr_flush_inv(
		PRMB(m_prm, 12) + v * 12, 6 * 48);
	int mk_was = mskp_on; mskp_rt(0);
	GX2SetColorBuffer(&o_vovr, GX2_RENDER_TARGET_0);
	GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires, OVR_H * gx2_vres,
		0.0f, 1.0f);
	set_op_state();
	GX2SetAttribBuffer(3, PRMSZ(m_prm, 12), 48, PRMB(m_prm, 12));
	GX2SetPixelTexture(o_park_ok ? &o_park_t : rep_tex(), 3);
	GX2SetPixelTexture(o_park_ok ? &o_park_t : rep_tex(), 1);
	park_rt1();
	set_blend(0, 1);
	GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
	{
		int sx = x0, sy = 512 + y0,
		    sw = x1 - x0, sh = y1 - y0;
		if (sx < 0) { sw += sx; sx = 0; }
		if (sy < 0) { sh += sy; sy = 0; }
		if (sx + sw > VRAM_W) sw = VRAM_W - sx;
		if (sy + sh > OVR_H)  sh = OVR_H - sy;
		if (sw < 0) sw = 0;
		if (sh < 0) sh = 0;
		GX2SetScissor((uint32_t)(sx * gx2_hires),
			(uint32_t)(sy * gx2_vres),
			(uint32_t)(sw * gx2_hires),
			(uint32_t)(sh * gx2_vres));
	}
	rts_sample_all();
	rts_wrect(2, x0, y0, x1, y1, xy, 6);
	V1S_DECL_DRAW(GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, v, 1));
	o_ndraws++;
	int kx0 = x0, ky0 = y0 + o_vyshift,
	    kx1 = x1, ky1 = y1 + o_vyshift;
	if (ky0 < 0) { ky0 = 0; }
	if (ky1 > 512) ky1 = 512;
	if (ky1 > ky0) {
		const int wpr = VRAM_W / 32;
		int base_v = o_mk_v;
		int ry0 = y0 > -o_vyshift ? y0 : -o_vyshift;
		int ry1 = y1 < 512 - o_vyshift ? y1 : 512 - o_vyshift;
		int rx1 = x1 < VRAM_W ? x1 : VRAM_W;
		for (int y = ry0; y < ry1; y++) {
			if (o_mk_v + 6 > GX2_MK_END) break;
			const uint32_t *ur = fb_unsynced + y * wpr;
			int rx = x0 > 0 ? x0 : 0;
			while (rx < rx1) {
				while (rx < rx1 &&
				       (ur[rx >> 5] >> (rx & 31)) & 1) rx++;
				int rx0 = rx;
				while (rx < rx1 &&
				       !((ur[rx >> 5] >> (rx & 31)) & 1)) rx++;
				if (rx <= rx0) break;
				if (o_mk_v + 6 > GX2_MK_END) break;
				int v2 = o_mk_v;
				float *kxy = rep_xy + v2 * 2,
				      *kuv = rep_uv + v2 * 2;
				kxy[0]=rx0; kxy[1]=(float)(y + 1);
				kxy[2]=rx;  kxy[3]=(float)(y + 1);
				kxy[4]=rx;  kxy[5]=(float)y;
				kxy[6]=rx0; kxy[7]=(float)(y + 1);
				kxy[8]=rx;  kxy[9]=(float)y;
				kxy[10]=rx0; kxy[11]=(float)y;
				for (int k = 0; k < 6; k++) {
					kuv[k*2+0] = kuv[k*2+1] = 0.0f;
					rep_col[v2 + k] =
						(GX2VertColor){ 0, 0, 0, 0 };
					float *p = PRMB(m_prm, 12) +
						(v2 + k) * 12;
					p[0] = 2.0f / VRAM_W;
					p[1] = -2.0f / OVR_H;
					p[2] = -1.0f;
					p[3] = 1.0f - (float)o_vyshift *
						(2.0f / OVR_H);
					p[4] = p[5] = p[6] = p[7] = 0.0f;
					p[8] = 128.0f;
					p[9] = (float)((gx2_hshift << 6) | (gx2_vshift << 17));
				}
				o_mk_v += 6; o_mk_i += 6;
			}
		}
		if (o_mk_v > base_v) {
			attr_flush_inv_xk(rep_xy + base_v * 2, (o_mk_v - base_v), 8);
			attr_flush_inv_xk(rep_uv + base_v * 2, (o_mk_v - base_v), 8);
			attr_flush_inv_xk(rep_col + base_v, (o_mk_v - base_v), sizeof(GX2VertColor));
			attr_flush_inv_xk(PRMB(m_prm, 12) + base_v * 12, (o_mk_v - base_v), 48);
			int sx = kx0, sy = ky0,
			    sw = kx1 - kx0, sh = ky1 - ky0;
			if (sx < 0) { sw += sx; sx = 0; }
			if (sx + sw > VRAM_W) sw = VRAM_W - sx;
			if (sw < 0) sw = 0;
			GX2SetScissor((uint32_t)(sx * gx2_hires),
				(uint32_t)(sy * gx2_vres),
				(uint32_t)(sw * gx2_hires),
				(uint32_t)(sh * gx2_vres));
			{ int kxa = x0 > 0 ? x0 : 0;
			  rts_wrect(3, kxa, ry0, rx1, ry1, rep_xy + base_v * 2, o_mk_v - base_v); }
			V1S_DECL_DRAW(GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES,
				o_mk_v - base_v, base_v, 1));
			o_ndraws++;
		}
	}
	bmp_or(vovr_fresh, VRAM_W / 32, x0, y0, x1, y1);
	{ int qx0 = x0 < 0 ? 0 : x0, qy0 = y0 < 0 ? 0 : y0,
	      qx1 = x1 > VRAM_W ? VRAM_W : x1, qy1 = y1 > VRAM_H ? VRAM_H : y1;
	  if (qx1 > qx0 && qy1 > qy0)
		ovl_mark_cells(&ovr_r2m, qx0 >> 2, qy0 >> 2,
		       ((qx1 - 1) >> 2) + 1, ((qy1 - 1) >> 2) + 1); }
	if (gx2_nofbinv > 0) {
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			vsf->image, 64);
	} else {
		tex_inv_rows(vsf->image, vsf->imageSize, vsf->pitch * 4,
			(512 + y0) * gx2_vres - gx2_vres,
			(512 + y1) * gx2_vres + gx2_vres);
		if (ky1 > ky0)
			tex_inv_rows(vsf->image, vsf->imageSize,
				vsf->pitch * 4,
				ky0 * gx2_vres - gx2_vres,
				ky1 * gx2_vres + gx2_vres);
	}
	g_vram_touch(vsf);
	GX2SetColorBuffer(OP_RT1(), GX2_RENDER_TARGET_1);
	GX2SetColorBuffer(&o_fb, GX2_RENDER_TARGET_0);
	mskp_rt(mk_was);
	GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires, VRAM_H * gx2_vres,
		0.0f, 1.0f);
	set_op_state();
	mf_dirty(x0, y0, x1, y1);
	fb_syncs++;
	fbq_us += wiiu_tb_us(wiiu_tb_now() - _q0);
}

static int gx2_uplkill = -1;
static unsigned ovr_kl_restarts;
#define OVR_KILL_MAX 64
static struct { short x0, y0, x1, y1; unsigned char noreg; } ovr_kl[OVR_KILL_MAX];
static int ovr_kl_n;
static unsigned ovr_kl_rects, ovr_kl_flushes, ovr_kl_gated, ovr_kl_lost;
static unsigned ovr_kl_r2skip;
static unsigned ovr_kl_r1skip;
static unsigned long long ovr_kl_us;
static int ovr_kill_flush(void);
static int uplkill_on(void)
{
	if (gx2_uplkill < 0) {
		gx2_uplkill = 1;
		SysPrintf("[uplkill] on: a CPU write kills the overlay stamps it covers (live play)\n");
	}
	return gx2_uplkill > 0;
}
static int ovr_kill_add(int x0, int y0, int x1, int y1) {
	if (!uplkill_on()) return -1;
	if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
	if (x1 > VRAM_W) x1 = VRAM_W;
	if (y1 > VRAM_H) y1 = VRAM_H;
	if (x1 <= x0 || y1 <= y0)
		return -1;
	const int cw = (VRAM_W / 4) / 32;
	int cx0 = x0 >> 2, cy0 = y0 >> 2,
	    cx1 = ((x1 - 1) >> 2) + 1, cy1 = ((y1 - 1) >> 2) + 1;
	if (!bmp_any(fb_ovrmark, cw, cx0, cy0, cx1, cy1) &&
	    !bmp_any(ovr_r2m.f, cw, cx0, cy0, cx1, cy1)) {
		ovr_kl_gated++;
		return -1;
	}
	if (ovr_kl_n >= OVR_KILL_MAX)
		ovr_kill_flush();
	if (ovr_kl_n >= OVR_KILL_MAX) {
		ovr_kl_lost++;
		return -1;
	}
	ovr_kl[ovr_kl_n].x0 = (short)x0; ovr_kl[ovr_kl_n].y0 = (short)y0;
	ovr_kl[ovr_kl_n].x1 = (short)x1; ovr_kl[ovr_kl_n].y1 = (short)y1;
	ovr_kl[ovr_kl_n].noreg = 0;
	return ovr_kl_n++;
}
static int gx2_rectdead = -1;
static int rect_dead_ok(void)
{
	if (gx2_rectdead < 0) {
		gx2_rectdead = 1; SysPrintf("[uplkill] rect dead flag on: an opaque rect's draw kills its region half\n");
	}
	return gx2_rectdead > 0 && gx2_mirt1 <= 0 && gx2_preval <= 0 &&
	       gx2_skip_cnt <= 0 && o_vovr_t.surface.image != NULL;
}
static int k1_gate(int x0, int y0, int x1, int y1)
{
	if (gx2_k1 < 0) {
		gx2_k1 = 1; SysPrintf("[k1] whole-rect marker dead flag on (marker fill writes the overlay dead flag, kill half 0 skipped)\n");
	}
	if (gx2_k1 <= 0 || !o_psk1 || !uplkill_on() || !rect_dead_ok())
		return 0;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > VRAM_W) x1 = VRAM_W;
	if (y1 > VRAM_H) y1 = VRAM_H;
	if (x1 <= x0 || y1 <= y0)
		return 0;
	const int cw = (VRAM_W / 4) / 32;
	int cx0 = x0 >> 2, cy0 = y0 >> 2, cx1 = ((x1 - 1) >> 2) + 1, cy1 = ((y1 - 1) >> 2) + 1;
	return bmp_any(fb_ovrmark, cw, cx0, cy0, cx1, cy1) || bmp_any(ovr_r2m.f, cw, cx0, cy0, cx1, cy1);
}
static int rect_op_pre(const GX2Op *op)
{
	static uint16_t row[VRAM_W];
	int x0 = op->sx & 0xffff, x1 = (op->sx >> 16) & 0xffff;
	int y0 = op->sy & 0xffff, y1 = (op->sy >> 16) & 0xffff;
	uint16_t w = (uint16_t)op->cpy_off;
	int dead = 0;
	if (x1 > VRAM_W) x1 = VRAM_W;
	if (y1 > VRAM_H) y1 = VRAM_H;
	if (x1 <= x0 || y1 <= y0)
		return 0;
	int k = ovr_kill_add(x0, y0, x1, y1);
	if (k >= 0 && rect_dead_ok()) {
		ovr_kl[k].noreg = 1;
		dead = 1;
	}
	for (int x = x0; x < x1; x++)
		row[x] = w;
	g_vram_stage_src(x0, y0, x1, y1, row, 0);
	for (int y = y0; y < y1; y++) {
		uint16_t *sr = vram_sync + y * VRAM_W;
		for (int x = x0; x < x1; x++)
			sr[x] = w;
		po_span(y, x0, x1, 0);
	}
	return dead;
}
static void ovr_kill_marker(const GX2Op *op)
{
	if (!uplkill_on())
		return;
	if ((op->mflags & 1) || op->cov < 0) {
		int k = ovr_kill_add(op->bx, op->by, op->bx + op->bw, op->by + op->bh);
		if ((op->mflags & 1) && k >= 0 && k1_drew) ovr_kl[k].noreg = 2;
		k1_drew = 0;
		return;
	}
	k1_drew = 0;
	const uint16_t *cov = rep_cov + op->cov;
	int rx0 = -1, rx1 = -1, ry0 = -1;
	for (int r = 0; r < op->bh; r++) {
		int y = op->by + r;
		int x0 = cov[r * 2], x1 = cov[r * 2 + 1];
		if (x0 < op->bx) x0 = op->bx;
		if (x1 > op->bx + op->bw) x1 = op->bx + op->bw;
		if (x0 >= x1) {
			if (ry0 >= 0) ovr_kill_add(rx0, ry0, rx1, y);
			ry0 = -1;
			continue;
		}
		if (ry0 >= 0 && rx0 == x0 && rx1 == x1)
			continue;
		if (ry0 >= 0) ovr_kill_add(rx0, ry0, rx1, y);
		rx0 = x0; rx1 = x1; ry0 = y;
	}
	if (ry0 >= 0) ovr_kill_add(rx0, ry0, rx1, op->by + op->bh);
}
static void ovr_kill_draw(GX2Surface *vsf, int base_v,
			  int ry0, int ry1, int sy0, int sy1)
{
	attr_flush_inv_xk(rep_xy + base_v * 2, (o_mk_v - base_v), 8);
	attr_flush_inv_xk(rep_uv + base_v * 2, (o_mk_v - base_v), 8);
	attr_flush_inv_xk(rep_col + base_v, (o_mk_v - base_v), sizeof(GX2VertColor));
	attr_flush_inv_xk(PRMB(m_prm, 12) + base_v * 12, (o_mk_v - base_v), 48);
	int mk_was = mskp_on; mskp_rt(0);
	GX2SetColorBuffer(&o_vovr, GX2_RENDER_TARGET_0);
	GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires,
		OVR_H * gx2_vres, 0.0f, 1.0f);
	set_op_state();
	GX2SetAttribBuffer(3, PRMSZ(m_prm, 12), 48, PRMB(m_prm, 12));
	GX2SetPixelTexture(o_park_ok ? &o_park_t : rep_tex(), 3);
	GX2SetPixelTexture(o_park_ok ? &o_park_t : rep_tex(), 1);
	park_rt1();
	set_blend(0, 1);
	GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
	GX2SetScissor(0, 0, (uint32_t)(VRAM_W * gx2_hires),
		(uint32_t)(OVR_H * gx2_vres));
	if (rts_track) {
		float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
		for (int i = base_v; i < o_mk_v; i++) {
			float x = rep_xy[i * 2], y = rep_xy[i * 2 + 1];
			if (x < bx0) bx0 = x; if (x > bx1) bx1 = x;
			if (y < by0) by0 = y; if (y > by1) by1 = y;
		}
		rts_wrect(7, (int)floorf(bx0), (int)floorf(by0), (int)ceilf(bx1), (int)ceilf(by1), NULL, 0);
	}
	V1S_DECL_DRAW(GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, o_mk_v - base_v,
		base_v, 1));
	o_ndraws++;
	if (gx2_nofbinv > 0) {
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			vsf->image, 64);
	} else {
		if (ry1 > ry0)
			tex_inv_rows(vsf->image, vsf->imageSize,
				vsf->pitch * 4,
				ry0 * gx2_vres - gx2_vres,
				ry1 * gx2_vres + gx2_vres);
		if (sy1 > sy0)
			tex_inv_rows(vsf->image, vsf->imageSize,
				vsf->pitch * 4,
				sy0 * gx2_vres - gx2_vres,
				sy1 * gx2_vres + gx2_vres);
	}
	g_vram_touch(vsf);
	GX2SetColorBuffer(OP_RT1(), GX2_RENDER_TARGET_1);
	GX2SetColorBuffer(&o_fb, GX2_RENDER_TARGET_0);
	mskp_rt(mk_was);
	GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires,
		VRAM_H * gx2_vres, 0.0f, 1.0f);
	set_op_state();
}

static int ovr_kill_flush(void)
{
	GT_GUARD();
	if (!ovr_kl_n)
		return 0;
	GX2Surface *vsf = &o_vovr_t.surface;
	if (!vsf->image) { ovr_kl_n = 0; return 0; }
	unsigned long long _k0 = wiiu_tb_now();
	opsc_dirty();
	const int k1_pts = o_ovr_n || o_ovr_cpu_y1 >= o_ovr_cpu_y0;
	ovr_flush();
	marker_batch_draw();
	if (!mk_reserve()) {
		ovr_kl_lost += ovr_kl_n; ovr_kl_n = 0;
		return 0;
	}
	int base_v = o_mk_v, ry0 = OVR_H, ry1 = 0, sy0 = OVR_H, sy1 = 0;
	for (int k = 0; k < ovr_kl_n; k++) {
		int x0 = ovr_kl[k].x0, y0 = ovr_kl[k].y0,
		    x1 = ovr_kl[k].x1, y1 = ovr_kl[k].y1;
		for (int half = 0; half < 2; half++) {
			int qy0 = y0, qy1 = y1;
			float shift;
			if (half == 0) {
				if (ovr_kl[k].noreg == 1 || (ovr_kl[k].noreg == 2 && !k1_pts)) {
					ovr_kl_r1skip++;
					if (ovr_kl[k].noreg == 2) k1_skips++;
					continue;
				}
				if (qy0 < -o_vyshift) qy0 = -o_vyshift;
				if (qy1 > 512 - o_vyshift) qy1 = 512 - o_vyshift;
				if (qy1 <= qy0) continue;
				shift = (float)o_vyshift;
				if (qy0 + o_vyshift < ry0) ry0 = qy0 + o_vyshift;
				if (qy1 + o_vyshift > ry1) ry1 = qy1 + o_vyshift;
			} else {
				if (!bmp_any(ovr_r2m.f, (VRAM_W / 4) / 32, x0 >> 2,
					     qy0 >> 2, ((x1 - 1) >> 2) + 1,
					     ((qy1 - 1) >> 2) + 1)) {
					ovr_kl_r2skip++;
					continue;
				}
				shift = 512.0f;
				if (512 + qy0 < sy0) sy0 = 512 + qy0;
				if (512 + qy1 > sy1) sy1 = 512 + qy1;
			}
			if (o_mk_v + 6 > GX2_MK_END) {
				if (o_mk_v > base_v)
					ovr_kill_draw(vsf, base_v, ry0, ry1, sy0, sy1);
				if (!mk_wrap()) {
					ovr_kl_lost += (unsigned)(ovr_kl_n - k);
					ovr_kl_n = 0;
					return 0;
				}
				o_mk_v = rep_nv; o_mk_i = rep_ni;
				mk_i0 = -1;
				base_v = o_mk_v;
				ry0 = OVR_H; ry1 = 0; sy0 = OVR_H; sy1 = 0;
				ovr_kl_restarts++;
				if (o_mk_v + 6 > GX2_MK_END) {
					if (++ovr_kl_lost <= 20)
						SysPrintf("[uplkill] rect dropped: pools full (nv=%d ni=%d)\n",
							  rep_nv, rep_ni);
					continue;
				}
			}
			int v2 = o_mk_v;
			float *kxy = rep_xy + v2 * 2, *kuv = rep_uv + v2 * 2;
			kxy[0]=x0; kxy[1]=(float)qy1;
			kxy[2]=x1; kxy[3]=(float)qy1;
			kxy[4]=x1; kxy[5]=(float)qy0;
			kxy[6]=x0; kxy[7]=(float)qy1;
			kxy[8]=x1; kxy[9]=(float)qy0;
			kxy[10]=x0; kxy[11]=(float)qy0;
			for (int j = 0; j < 6; j++) {
				kuv[j*2+0] = kuv[j*2+1] = 0.0f;
				rep_col[v2 + j] = (GX2VertColor){ 0, 0, 0, 0 };
				float *p = PRMB(m_prm, 12) + (v2 + j) * 12;
				p[0] = 2.0f / VRAM_W;
				p[1] = -2.0f / OVR_H;
				p[2] = -1.0f;
				p[3] = 1.0f - shift * (2.0f / OVR_H);
				p[4] = p[5] = p[6] = p[7] = 0.0f;
				p[8] = 128.0f;
				p[9] = (float)((gx2_hshift << 6) | (gx2_vshift << 17));
			}
			o_mk_v += 6; o_mk_i += 6;
		}
	}
	if (o_mk_v > base_v)
		ovr_kill_draw(vsf, base_v, ry0, ry1, sy0, sy1);
	const int cw = (VRAM_W / 4) / 32;
	for (int k = 0; k < ovr_kl_n; k++) {
		int x0 = ovr_kl[k].x0, y0 = ovr_kl[k].y0,
		    x1 = ovr_kl[k].x1, y1 = ovr_kl[k].y1;
		int cx0 = (x0 + 3) >> 2, cy0 = (y0 + 3) >> 2,
		    cx1 = x1 >> 2, cy1 = y1 >> 2;
		(void)cw; (void)cx0; (void)cy0; (void)cx1; (void)cy1;
		vovr_fresh_clr(x0, y0, x1, y1);
		mf_dirty(x0, y0, x1, y1);
	}
	ovr_kl_rects += (unsigned)ovr_kl_n;
	ovr_kl_n = 0;
	ovr_kl_us += wiiu_tb_us(wiiu_tb_now() - _k0);
	if ((ovr_kl_flushes++ & 255) == 0 || ovr_kl_flushes <= 8)
		SysPrintf("[uplkill] flushes=%u rects=%u gated_out=%u lost=%u restarts=%u r2skip=%u r1skip=%u us=%llu\n",
			ovr_kl_flushes, ovr_kl_rects, ovr_kl_gated,
			ovr_kl_lost, ovr_kl_restarts, ovr_kl_r2skip, ovr_kl_r1skip, ovr_kl_us);
	return 1;
}

static void fb_rep_tri(const GX2Op *op, int a, int b, int c,
		       float pgx, float pgy, int *fenced)
{
	GX2Surface *gsf = &g_vram[rep_sel].surface;
	if (!gsf->image)
		return;
	float x0 = rep_xy[a * 2],     y0 = rep_xy[a * 2 + 1];
	float x1 = rep_xy[b * 2],     y1 = rep_xy[b * 2 + 1];
	float x2 = rep_xy[c * 2],     y2 = rep_xy[c * 2 + 1];
	float u0 = rep_uv[a * 2] * 256.0f, v0 = rep_uv[a * 2 + 1] * 256.0f;
	float u1 = rep_uv[b * 2] * 256.0f, v1 = rep_uv[b * 2 + 1] * 256.0f;
	float u2 = rep_uv[c * 2] * 256.0f, v2 = rep_uv[c * 2 + 1] * 256.0f;
	float dx1 = x1 - x0, dy1 = y1 - y0, dx2 = x2 - x0, dy2 = y2 - y0;
	float det = dx1 * dy2 - dx2 * dy1;
	if (fabsf(det) < 0.01f)
		return;
	float du1 = u1 - u0, du2 = u2 - u0, dv1 = v1 - v0, dv2 = v2 - v0;
	float AU = (du1 * dy2 - du2 * dy1) / det;
	float BU = (du2 * dx1 - du1 * dx2) / det;
	float AV = (dv1 * dy2 - dv2 * dy1) / det;
	float BV = (dv2 * dx1 - dv1 * dx2) / det;
	int bx0 = (int)(x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2));
	int bx1 = (int)(x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2)) + 1;
	int by0 = (int)(y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2));
	int by1 = (int)(y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2)) + 1;
	int cx0 = op->dx < 0 ? 0 : op->dx, cy0 = op->dy < 0 ? 0 : op->dy;
	int cx1 = op->dx + op->cw > VRAM_W ? VRAM_W : op->dx + op->cw;
	int cy1 = op->dy + op->ch > VRAM_H ? VRAM_H : op->dy + op->ch;
	if (bx0 < 0) bx0 = 0; if (by0 < 0) by0 = 0;
	if (bx1 > VRAM_W) bx1 = VRAM_W; if (by1 > VRAM_H) by1 = VRAM_H;
	if (bx1 <= bx0 || by1 <= by0)
		return;
	int hit = 0;
	for (int cy = by0 >> 2; cy <= (by1 - 1) >> 2 && !hit; cy++)
		for (int cx = bx0 >> 2; cx <= (bx1 - 1) >> 2; cx++)
			if (fb_sampmap[(cy * (VRAM_W / 4) + cx) / 32] &
			    (1u << ((cy * (VRAM_W / 4) + cx) % 32))) {
				hit = 1;
				break;
			}
	if (!hit)
		return;
	if (cx0 > bx0) bx0 = cx0; if (cx1 < bx1) bx1 = cx1;
	if (cy0 > by0) by0 = cy0; if (cy1 < by1) by1 = cy1;
	if (bx1 <= bx0 || by1 <= by0)
		return;
	if (!*fenced) { if (gx2_nopoke <= 0) GX2DrawDone(); *fenced = 1; }
	uint32_t dp = gsf->pitch * 2;
	uint8_t *d = (uint8_t *)gsf->image;
	int sh = (op->bpp == 0) ? 2 : (op->bpp == 1) ? 1 : 0;
	int ntw = 1 << sh;
	float sgn = det > 0 ? -1.0f : 1.0f;
	for (int y = by0; y < by1; y++) {
		uint8_t *dr = d + (size_t)y * dp;
		for (int x = bx0; x < bx1; x++) {
			float px = x + 0.5f, py = y + 0.5f;
			float t0 = (px - x0) * (y1 - y0) - (py - y0) * (x1 - x0);
			float t1 = (px - x1) * (y2 - y1) - (py - y1) * (x2 - x1);
			float t2 = (px - x2) * (y0 - y2) - (py - y2) * (x0 - x2);
			if ((t0 * sgn < 0) || (t1 * sgn < 0) ||
			    (t2 * sgn < 0))
				continue;
			float tu = u0 + AU * (px - x0) + BU * (py - y0);
			float tv = v0 + AV * (px - x0) + BV * (py - y0);
			int stx = (int)floorf(pgx * ntw + tu);
			int sty = (int)floorf(pgy + tv);
			int wx = stx >> sh;
			if (wx < 0 || wx >= VRAM_W || sty < 0 || sty >= VRAM_H)
				continue;
			uint8_t *sr = d + (size_t)sty * dp;
			uint16_t sw = (uint16_t)(sr[wx * 2] |
				(sr[wx * 2 + 1] << 8));
			uint16_t w;
			if (op->bpp == 2)
				w = sw;
			else {
				uint32_t idx = (op->bpp == 1) ?
					(sw >> ((stx & 1) * 8)) & 0xff :
					(sw >> ((stx & 3) * 4)) & 0xf;
				int cxx = (op->clutP & 1023) + idx;
				int cyy = op->clutP >> 10;
				if (cxx >= VRAM_W || cyy >= VRAM_H)
					continue;
				const uint8_t *cr = d + (size_t)cyy * dp;
				w = (uint16_t)(cr[cxx * 2] |
					(cr[cxx * 2 + 1] << 8));
			}
			if (w == 0)
				continue;
			dr[x * 2] = (uint8_t)w;
			dr[x * 2 + 1] = (uint8_t)(w >> 8);
			fb_stpmap[(y * VRAM_W + x) >> 5] |=
				1u << ((y * VRAM_W + x) & 31);

		}
	}
	gv_foreign_mark(bx0, by0, bx1, by1);
}

static void o_probe_rect(int x, int y, int w, int h, int all) { }

typedef struct {
	const GX2Op    *ops;
	const uint16_t *cov, *snap, *msk;
	float          *xy, *uv, *qd, *qs;
	GX2VertColor   *col;
	uint16_t       *idx;
	int nops, ncov, cpy_len, msk_len, nv, ni, ndrop, sel, vsel;
	unsigned vrg;
	int sx, sy, w, h, noreplay;
	int bfb;
	const uint16_t *vram;
} RepJob;

static RepJob gx2w_job;
static OSThread gx2w_thread;
static uint8_t gx2w_stack[128 * 1024] __attribute__((aligned(16)));
static OSMessageQueue gx2w_jobq, gx2w_doneq;
static OSMessage gx2w_jobbuf[4], gx2w_donebuf[4];
static volatile int gx2w_pending;
static int gx2w_prepared;
static int gx2w_started;

extern int gx2_tw_emit, gx2_tw_ops, gx2_tw_fb_off, gx2_tw_fb_noraw, gx2_tw_fb_nonpow2,
	gx2_tw_fb_flags, gx2_tw_fb_emit, gx2_tw_fb_cm, gx2_tw_fb_other, gx2_tw_fb_carry;
void gx2tw_print_line(const char *where)
{
	SysPrintf("[gx2tw] emit=%d ops=%d ubershader=%u variant=%u v1=%u fb_off=%d fb_noraw=%d fb_nonpow2=%d fb_carry=%d fb_flags=%d fb_emit=%d fb_cm=%d fb_other=%d (%s, cumulative)\n",
		gx2_tw_emit, gx2_tw_ops, s_tw_ubershader, s_tw_variant, s_tw_v1, gx2_tw_fb_off, gx2_tw_fb_noraw,
		gx2_tw_fb_nonpow2, gx2_tw_fb_carry, gx2_tw_fb_flags, gx2_tw_fb_emit, gx2_tw_fb_cm, gx2_tw_fb_other, where);
}
static void replay_body(int src_x, int src_y, int w, int h);
static int fence_disabled(void);
static int stamps_waitable(void)
{
	extern int wiiu_frame_count(void);
	if (fence_disabled() || wiiu_frame_count() <= 0) return 0;
	if (gx2_on_cemu < 0) gx2_on_cemu = (OSGetCodegenCore() == 0); return !gx2_on_cemu;
}
static void rep_begin_job(const RepJob *j) {
	rep_ops = j->ops; rep_nops = j->nops; rep_cov = j->cov; rep_ncov = j->ncov;
	rep_snap = j->snap; rep_cpy_len = j->cpy_len;
	rep_msk = j->msk; rep_msk_len = j->msk_len;
	rep_xy = j->xy; rep_col = j->col; rep_uv = j->uv;
	rep_idx = j->idx; rep_qd = j->qd; rep_qs = j->qs;
	rep_nv = j->nv; rep_ni = j->ni; rep_ndrop = j->ndrop;
	rep_sel = j->sel;
	rep_bfb = j->bfb;
	rep_vram = j->vram;
}

volatile int wiiu_gx2w_parked = 0;

static volatile unsigned long long gx2w_t_job;
static volatile int gx2w_done_flag;
enum { WTL_W, WTL_DDL, WTL_DRG, WTL_RGN, WTL_S, WTL_C1, WTL_POST, WTL_J, WTL_UP, WTL_REP, WTL_DRS, WTL_REC, WTL_OTH,
       WTL_WAKE, WTL_SEEN, WTL_NF };
#define WTL_N 600
static uint16_t wtl_f[WTL_NF][WTL_N];
static int wtl_n, wtl_wb, wtl_rerun, wtl_nrg, wtl_ah;
static unsigned long long wtl_prev_end;
static volatile struct { unsigned long long t_send, t_start, t_done; unsigned up, rep, rec, drs, tot; } gx2wtl_w;
static struct { int valid; unsigned W, Ddl, Drg, rgn, J, up, rep, drs, rec, oth, wake, seen; } wtl_d;
static uint16_t wtl_cl(unsigned long long v) { return v > 65535 ? 65535 : (uint16_t)v; }
static int wtl_cmp(const void *a, const void *b) { return (int)*(const uint16_t *)a - (int)*(const uint16_t *)b; }
static void wtl_pq(int f, unsigned *p50, unsigned *p90)
{
	qsort(wtl_f[f], WTL_N, sizeof wtl_f[f][0], wtl_cmp);
	*p50 = wtl_f[f][WTL_N / 2]; *p90 = wtl_f[f][WTL_N * 9 / 10];
}
static void wtl_print(void)
{
	unsigned q[WTL_NF][2];
	int n_rg = wtl_nrg, n_dl = WTL_N - wtl_nrg;
	for (int f = 0; f < WTL_NF; f++) wtl_pq(f, &q[f][0], &q[f][1]);
	unsigned dl50 = 0, dl90 = 0, rg50 = 0, rg90 = 0;
	if (n_dl > 0) { dl50 = wtl_f[WTL_DDL][WTL_N - n_dl + n_dl / 2];
			dl90 = wtl_f[WTL_DDL][WTL_N - n_dl + n_dl * 9 / 10]; }
	if (n_rg > 0) { rg50 = wtl_f[WTL_DRG][WTL_N - n_rg + n_rg / 2];
			rg90 = wtl_f[WTL_DRG][WTL_N - n_rg + n_rg * 9 / 10]; }
	SysPrintf("[gx2tl] n=%d wb=%d cb=%d rerun=%d nrg=%d ah=%d us p50/p90 W %u/%u Ddl %u/%u Drg %u/%u rgn %u/%u S %u/%u c1 %u/%u post %u/%u\n",
		  WTL_N, wtl_wb, WTL_N - wtl_wb, wtl_rerun, n_rg, wtl_ah, q[WTL_W][0], q[WTL_W][1], dl50, dl90, rg50, rg90,
		  q[WTL_RGN][0], q[WTL_RGN][1], q[WTL_S][0], q[WTL_S][1], q[WTL_C1][0], q[WTL_C1][1], q[WTL_POST][0], q[WTL_POST][1]);
	SysPrintf("[gx2tl2] J %u/%u up %u/%u rep %u/%u drs %u/%u rec %u/%u oth %u/%u wake %u/%u seen %u/%u\n",
		  q[WTL_J][0], q[WTL_J][1], q[WTL_UP][0], q[WTL_UP][1], q[WTL_REP][0], q[WTL_REP][1], q[WTL_DRS][0], q[WTL_DRS][1],
		  q[WTL_REC][0], q[WTL_REC][1], q[WTL_OTH][0], q[WTL_OTH][1], q[WTL_WAKE][0], q[WTL_WAKE][1],
		  q[WTL_SEEN][0], q[WTL_SEEN][1]);
	{ static unsigned p[14]; unsigned c[14];
	  for (int k = 0; k < 7; k++) { c[2 * k] = s_dtr[k][0]; c[2 * k + 1] = s_dtr[k][1]; }
	  SysPrintf("[drwhy] clean/rearm per window: T %u/%u off %u/%u Tnofresh %u/%u Tseed %u/%u Lseed %u/%u Lburst %u/%u Lquiet %u/%u\n",
		    c[0] - p[0], c[1] - p[1], c[2] - p[2], c[3] - p[3], c[4] - p[4], c[5] - p[5], c[6] - p[6], c[7] - p[7],
		    c[8] - p[8], c[9] - p[9], c[10] - p[10], c[11] - p[11], c[12] - p[12], c[13] - p[13]);
	  for (int i = 0; i < 14; i++) p[i] = c[i]; }
	wtl_n = 0; wtl_wb = 0; wtl_rerun = 0; wtl_nrg = 0; wtl_ah = 0;
}
static void wtl_row(unsigned long long p0, unsigned long long s_us, unsigned long long end, int ahead)
{
	if (!wtl_d.valid) return;
	wtl_d.valid = 0;
	const int i = wtl_n++;
	unsigned long long c1 = wtl_prev_end ? wiiu_tb_us(p0 - wtl_prev_end) : 0;
	wtl_prev_end = end;
	wtl_f[WTL_W][i] = wtl_cl(wtl_d.W); wtl_f[WTL_DDL][i] = wtl_cl(wtl_d.Ddl); wtl_f[WTL_DRG][i] = wtl_cl(wtl_d.Drg);
	wtl_f[WTL_RGN][i] = wtl_cl(wtl_d.rgn); wtl_f[WTL_S][i] = wtl_cl(s_us); wtl_f[WTL_C1][i] = wtl_cl(c1);
	wtl_f[WTL_POST][i] = wtl_cl(wiiu_tb_us(end - p0)); wtl_f[WTL_J][i] = wtl_cl(wtl_d.J);
	wtl_f[WTL_UP][i] = wtl_cl(wtl_d.up); wtl_f[WTL_REP][i] = wtl_cl(wtl_d.rep); wtl_f[WTL_DRS][i] = wtl_cl(wtl_d.drs);
	wtl_f[WTL_REC][i] = wtl_cl(wtl_d.rec); wtl_f[WTL_OTH][i] = wtl_cl(wtl_d.oth); wtl_f[WTL_WAKE][i] = wtl_cl(wtl_d.wake);
	wtl_f[WTL_SEEN][i] = wtl_cl(wtl_d.seen);
	if (wtl_d.W > 200) wtl_wb++;
	if (wtl_d.Drg) wtl_nrg++;
	if (ahead) wtl_ah++;
	if (wtl_n == WTL_N) wtl_print();
}
#define MODEC_DL_BYTES (2u << 20)
static uint8_t *modec_dl[2];
static volatile uint32_t modec_sz[2];
static OSTime modec_ts[2];
static unsigned dlts_p[8];
static uint64_t dlts_g[8][2] __attribute__((aligned(64)));
static OSTime dlts_c[8];
static unsigned dlts_k;
static unsigned long long dlts_q_sum, dlts_q_max, dlts_d_sum, dlts_n;
static unsigned dlts_qa[60], dlts_da[60];
static int dlts_cmp(const void *a, const void *b)
{ unsigned x = *(const unsigned *)a, y = *(const unsigned *)b; return x < y ? -1 : x > y; }
static void dlts_collect(void)
{
	unsigned r = (dlts_k + 4) & 7;
	DCInvalidateRange(dlts_g[r], 16);
	DCInvalidateRange(presg, sizeof presg);
	uint64_t pe = presg[dlts_p[r] & 7];
	if (dlts_c[r] && pe && dlts_g[r][0] >= pe && dlts_g[r][1] >= dlts_g[r][0]) {
		unsigned long long q = wiiu_tb_us(dlts_g[r][0] - pe);
		unsigned long long d = wiiu_tb_us(dlts_g[r][1] - dlts_g[r][0]);
		if (q < 1000000 && d < 1000000) {
			dlts_qa[dlts_n] = (unsigned)q; dlts_da[dlts_n] = (unsigned)d;
			dlts_q_sum += q; dlts_d_sum += d; dlts_n++;
			if (q > dlts_q_max) dlts_q_max = q;
		}
	}
	dlts_g[r][0] = dlts_g[r][1] = 0; dlts_c[r] = 0;
	DCFlushRange(dlts_g[r], 16);
	if (dlts_n >= 60) {
		qsort(dlts_qa, 60, sizeof *dlts_qa, dlts_cmp);
		qsort(dlts_da, 60, sizeof *dlts_da, dlts_cmp);
		SysPrintf("[dlts] gap avg=%llu p50=%u p90=%u max=%llu | dl avg=%llu p50=%u p90=%u us (n=%llu)\n",
			  dlts_q_sum / dlts_n, dlts_qa[30], dlts_qa[54], dlts_q_max,
			  dlts_d_sum / dlts_n, dlts_da[30], dlts_da[54], dlts_n);
		dlts_q_sum = dlts_q_max = dlts_d_sum = dlts_n = 0;
	}
}
static int gx2w_stageord;
static volatile int gx2w_trace;
static void gx2w_tr(const char *step, int a)
{
	if (gx2w_trace <= 0) return;
	extern void wiiu_log_send(const char *);
	extern uint32_t OSGetCoreId(void);
	char b[96];
	snprintf(b, sizeof b, "[wtr] %s %d core%u t=%llu\n", step, a,
		 (unsigned)OSGetCoreId(),
		 (unsigned long long)OSTicksToMilliseconds(OSGetSystemTime()));
	wiiu_log_send(b);
}
static int gx2w_nocall;
static int gx2w_dlcmp;
static uint8_t *modec_cmp;
static void modec_dlcmp(int sel)
{
	static unsigned n_job, n_same, n_diff, n_dump;
	if (!modec_cmp) {
		modec_cmp = memalign(0x100, MODEC_DL_BYTES);
		if (!modec_cmp) { gx2w_dlcmp = 0; return; }
		memset(modec_cmp, 0, MODEC_DL_BYTES);
		DCFlushRange(modec_cmp, MODEC_DL_BYTES);
		DCInvalidateRange(modec_cmp, MODEC_DL_BYTES);
	}
	if (GX2GetDisplayListWriteStatus()) return;
	we_dlrec = 1;
	GX2BeginDisplayListEx(modec_cmp, MODEC_DL_BYTES, GX2_FALSE);
	we_drain_ex(1);
	uint32_t sz1 = GX2EndDisplayList(modec_cmp);
	we_dlrec = 0;
	uint32_t sz0 = modec_sz[sel];
	DCInvalidateRange(modec_dl[sel], sz0);
	DCInvalidateRange(modec_cmp, sz1);
	const uint32_t *a = (const uint32_t *)modec_dl[sel];
	const uint32_t *b = (const uint32_t *)modec_cmp;
	uint32_t nw = (sz0 < sz1 ? sz0 : sz1) / 4, ndw = 0, first = ~0u;
	for (uint32_t i = 0; i < nw; i++)
		if (a[i] != b[i]) { if (first == ~0u) first = i; ndw++; }
	n_job++;
	if (sz0 == sz1 && ndw == 0) n_same++;
	else {
		n_diff++;
		if (n_diff <= 6) {
			SysPrintf("[dlcmp] job %u sel=%d sz0=%u sz1=%u diffdw=%u first=%u\n",
				  n_job, sel, (unsigned)sz0, (unsigned)sz1,
				  (unsigned)ndw, (unsigned)first);
			if (first != ~0u) {
				uint32_t f0 = first >= 4 ? first - 4 : 0;
				for (uint32_t i = f0; i < f0 + 12 && i < nw; i++)
					SysPrintf("[dlcmp]  +%05x c0=%08x c1=%08x%s\n",
						  (unsigned)(i * 4), (unsigned)a[i],
						  (unsigned)b[i], a[i] != b[i] ? " *" : "");
			}
		}
		if (n_dump < 2) {
			char pth[96];
			snprintf(pth, sizeof pth, WS_SD_ROOT "/dlc0_%u.bin", n_dump);
			FILE *f = fopen(pth, "wb");
			if (f) { fwrite(a, 1, sz0, f); fclose(f); }
			snprintf(pth, sizeof pth, WS_SD_ROOT "/dlc1_%u.bin", n_dump);
			f = fopen(pth, "wb");
			if (f) { fwrite(b, 1, sz1, f); fclose(f); }
			n_dump++;
		}
	}
	{ static unsigned n_big;
	  if (sz0 >= 20000 && n_big < 3) {
		char pth[96];
		snprintf(pth, sizeof pth, WS_SD_ROOT "/dlbig_%u.bin", n_big);
		FILE *f = fopen(pth, "wb");
		if (f) { fwrite(a, 1, sz0, f); fclose(f); }
		SysPrintf("[dlcmp] dumped big DL %u: job %u sel=%d sz=%u same=%d\n",
			  n_big, n_job, sel, (unsigned)sz0,
			  (int)(sz0 == sz1 && ndw == 0));
		n_big++;
	  } }
	if ((n_job & 127) == 1)
		SysPrintf("[dlcmp] jobs=%u same=%u diff=%u\n", n_job, n_same, n_diff);
}
static void modec_dl_open(int sel)
{
	GX2BeginDisplayListEx(modec_dl[sel], MODEC_DL_BYTES, GX2_FALSE);
}
static uint32_t modec_dl_close(int sel)
{
	return GX2EndDisplayList(modec_dl[sel]);
}
static void gx2w_modeb_ctx(void)
{
	V1S_CTX_RESET();
	GX2SetContextState(o_ctx ? o_ctx : NULL);
}
static void modec_record(int sel)
{
	GT_GUARD();
	sel &= 1;
	if (!modec_dl[sel]) {
		modec_sz[sel] = 0;
		return;
	}
	{ static int scrubbed[2];
	  if (!scrubbed[sel]) {
		DCInvalidateRange(modec_dl[sel], MODEC_DL_BYTES);
		scrubbed[sel] = 1;
	  } }
	for (int i = 0; i < we_ring_n; i++)
		if (we_ring[i].op == WE_CB) { modec_sz[sel] = 0; if (gx2_wbfb && bfb_job_seen) bfb_dl_refused++; return; }
	for (int i = 0; i < we_ring_n; i++)
		if (we_ring[i].op == WE_GCOPY) { modec_sz[sel] = 0; if (gx2_wbfb && bfb_job_seen) bfb_dl_refused++; return; }
	{ static unsigned n_stg, n_all;
	  int seen_draw = 0, late = 0;
	  n_all++;
	  for (int i = 0; i < we_ring_n && !late; i++) {
		uint32_t op = we_ring[i].op;
		if (op == WE_DRAWE || op == WE_DRAWEI || op == WE_DRAWEII)
			seen_draw = 1;
		else if (op == WE_STAGE && seen_draw)
			late = 1;
	  }
	  if (late) {
		if ((n_stg++ & 0xff) == 0)
			SysPrintf("[modec] late stage in %u of %u jobs%s\n",
				  n_stg, n_all, gx2w_stageord ?
				  " -> core-1 drain" : " (DL anyway)");
		if (gx2w_stageord) {
			modec_sz[sel] = 0;
			return;
		}
	  } }
	static int nlog = 0;
	int lg = nlog < 4; nlog++;
	if (lg) SysPrintf("[modec] begin sel=%d n=%d\n", sel, we_ring_n);
	we_dlrec = 1;
	modec_dl_open(sel);
	if (lg) SysPrintf("[modec] dl open\n");
	int n = we_ring_n;
	we_drain_ex(1);
	modec_sz[sel] = modec_dl_close(sel);
	if (modec_sz[sel] > gx2w_dlmax) gx2w_dlmax = modec_sz[sel];
	we_dlrec = 0;
	if (lg) SysPrintf("[modec] dl closed n=%d sz=%u\n", n, (unsigned)modec_sz[sel]);
	if (modec_sz[sel] == 0 || modec_sz[sel] >= MODEC_DL_BYTES) {
		modec_sz[sel] = 0;
		return;
	}
}
static int gx2w_stalltest;
static int gx2w_main(int argc, const char **argv)
{
	(void)argc; (void)argv;
	unsigned njobs = 0;
	for (;;) {
		OSMessage msg;
		wiiu_gx2w_parked = 1;
		OSReceiveMessage(&gx2w_jobq, &msg, OS_MESSAGE_FLAGS_BLOCKING);
		wiiu_gx2w_parked = 0;
		extern volatile int wiiu_wd_exit;
		if (wiiu_wd_exit || wiiu_backgrounded || wiiu_exiting) {
			wiiu_gx2w_parked = 1;
			OSSendMessage(&gx2w_doneq, &msg, 0);
			continue;
		}
		const RepJob *j = (const RepJob *)msg.message;
		const int _wtl = gx2wtl_on;
		unsigned long long _wt0 = 0, _wt1 = 0, _wt2 = 0, _wt3 = 0;
		if (_wtl) { _wt0 = wiiu_tb_now(); gx2wtl_drs_tb = 0; }
		if (gx2w_stalltest && ++njobs == 30)
			OSSleepTicks(OSMillisecondsToTicks(800));
		if (gx2_modeb())
			gx2w_modeb_ctx();
		wiiu_gx2_ctx_drain_reset();
		unsigned long long _jt0 = wiiu_tb_now();
		modec_sz[j->sel & 1] = 0;
		{ extern uint32_t OSGetCoreId(void);
		  uint32_t bc = OSGetCoreId() % 3;
		  bl_pos[bc] = (j->sel & 1) * (BL_RING_VERTS / 2);
		  bl_lim[bc] = bl_pos[bc] + BL_RING_VERTS / 2; }
		gx2w_tr("job-start", j->sel);
		rep_begin_job(j);
		upload_frame_body(j->vram, j->sx, j->sy, j->w, j->h);
		if (_wtl) _wt1 = wiiu_tb_now();
		gx2w_tr("job-upload", j->nops);
		if (!j->noreplay)
			replay_body(j->sx, j->sy, j->w, j->h);
			mskp_rt(0);
		if (_wtl) _wt2 = wiiu_tb_now();
		gx2w_tr("job-replay", we_ring_n);
		if (gx2w_flag() == 3 && !gx2w_failed && !we_ring_ovf)
			modec_record(j->sel);
		gx2w_t_job += wiiu_tb_us(wiiu_tb_now() - _jt0);
		if (_wtl) {
			_wt3 = wiiu_tb_now();
			gx2wtl_w.t_start = _wt0;
			gx2wtl_w.up = (unsigned)wiiu_tb_us(_wt1 - _jt0);
			gx2wtl_w.rep = (unsigned)wiiu_tb_us(_wt2 - _wt1);
			gx2wtl_w.rec = (unsigned)wiiu_tb_us(_wt3 - _wt2);
			gx2wtl_w.drs = (unsigned)wiiu_tb_us(gx2wtl_drs_tb);
			gx2wtl_w.tot = (unsigned)wiiu_tb_us(_wt3 - _jt0);
		}
		if (gx2_modeb()) {
			GX2DrawDone();
		}
		{ static int jl = 0;
		  if ((jl++ & 0x3f) == 0)
			SysPrintf("[gx2w] job nops=%d nv=%d ring=%d "
				"sel=%d src=%d,%d\n",
				j->nops, j->nv, we_ring_n, j->sel,
				j->sx, j->sy); }
		gx2w_tr("job-done", gx2w_failed);
		if (_wtl) gx2wtl_w.t_done = wiiu_tb_now();
		gx2w_done_flag = 1;
		OSSendMessage(&gx2w_doneq, &msg, 0);
	}
	return 0;
}

static int gx2w_src;
static int gx2w_flag(void)
{
	static int v = -1;
	if (v < 0) {
		extern const char *wiiu_cfg_get(const char *); extern int wiiu_gx2w_parse(int, const char *, int, int *);
		const char *cv = NULL; int nw = 0;
		int ch = -2; if (cv || nw) ch = -2;
		v = wiiu_gx2w_parse(nw, cv, ch, &gx2w_src);
	}
	return v;
}
int wiiu_gx2w_mode(void) { return gx2w_flag(); }
static int gx2w_core_src;
int wiiu_gx2w_core(void)
{
	static int c = -1;
	if (c < 0) {
		extern const char *wiiu_cfg_get(const char *); extern int wiiu_gx2wcore_parse(int, int, const char *, int, int *);
		int mode = gx2w_flag(); const char *cv = NULL; int ch = -2;
		c = wiiu_gx2wcore_parse(mode, gx2w_src, cv, ch, &gx2w_core_src);
	}
	return c;
}
void wiiu_gx2_defaults_log(int gx2on, int gsrc)
{
	extern const char *wiiu_src_name(int);
	static int done;
	int hs = 0, h, wk, core;
	if (done) return;
	done = 1;
	h = gx2_hires_resolve(&hs);
	wk = gx2w_flag();
	core = wiiu_gx2w_core();
	SysPrintf("[defaults] gx2=%d src=%s hires=%d src=%s wk=%d core=%d src=%s csrc=%s\n",
		  gx2on, wiiu_src_name(gsrc), h, wiiu_src_name(hs), wk, core,
		  wiiu_src_name(gx2w_src), wiiu_src_name(gx2w_core_src));
	gx2_hires_say_refused();
}
static int gx2_modeb(void)
{
	if (gx2_on_cemu < 0)
		gx2_on_cemu = (OSGetCodegenCore() == 0);
	return !gx2_on_cemu && gx2w_flag() == 2;
}
int wiiu_gx2w_modeb(void) { return gx2_modeb(); }
static int gx2w_killed;
static int gx2w_usable(void)
{

	static int dumpf = -1;
	if (gx2w_killed) return 0;
	if (gx2w_flag() <= 0 || gx2_r_enabled <= 0) return 0;
	extern int gx2_bfb_rec;
	if (gx2_bfb_rec && gx2_blendfb > 0 && !gx2_wbfb) return 0;
	if (!o_fb_seeded || o_dump_armed >= 0) return 0;
	return 1; }
static int gx2w_orphan;
static int gx2w_orphan_busy(void)
{
	if (!gx2w_orphan) return 0;
	OSMessage msg;
	if (OSReceiveMessage(&gx2w_doneq, &msg, OS_MESSAGE_FLAGS_NONE)) {
		gx2w_orphan = 0;
		we_ring_n = 0; we_ring_ovf = 0;
		SysPrintf("[gx2w] stalled worker finished — serial path resumes\n");
		return 0;
	}
	return 1;
}
int wiiu_gx2w_pending(void) { return gx2w_pending || gx2w_orphan_busy(); }
int wiiu_gx2w_active(void)  { return gx2w_started && gx2w_usable(); }
int wiiu_gx2w_inflight(void) { return gx2w_pending; }

static int gx2w_own_sel = -1;

static unsigned long long gx2w_t_wait, gx2w_t_drain, gx2w_n_drain;
static void gx2w_drain_locked(void)
{
	GT_GUARD();
	if (!gx2w_pending) return;
	unsigned long long _dw0 = wiiu_tb_now();
	if (wiiu_exiting) {
		gx2w_pending = 0;
		gx2w_own_sel = -1;
		we_ring_n = 0; we_ring_ovf = 0;
		gx2_x10_drain(&s_x10, 1);
		return;
	}
	OSMessage msg;
	{ extern volatile int wiiu_backgrounded;
	  if (wiiu_backgrounded) {
		gx2w_tr("bg-drain-begin", gx2w_pending);
		int ok = 0;
		for (int i = 0; i < 100 && !ok; i++) {
			if (OSReceiveMessage(&gx2w_doneq, &msg,
					OS_MESSAGE_FLAGS_NONE)) ok = 1;
			else OSSleepTicks(OSMillisecondsToTicks(5));
		}
		if (!ok) { gx2w_killed = 1; gx2w_orphan = 1; }
		SysPrintf("[gx2w] backgrounded: job dropped%s\n",
			  ok ? "" : " (worker stalled — disabled)");
		gx2w_tr("bg-drain-dropped", ok);
		gx2w_pending = 0;
		gx2w_own_sel = -1;
		modec_sz[0] = modec_sz[1] = 0;
		we_ring_n = 0; we_ring_ovf = 0;
		gx2_x10_drain(&s_x10, 1);
		return;
	  } }
	int got = 0;
	static int drain_us = -1;
	if (drain_us < 0) {
		drain_us = 100;
		SysPrintf("[gx2w] drain poll %d us\n", drain_us);
	}
	int lim = 500000 / drain_us;
	for (int i = 0; i < lim; i++) { if (OSReceiveMessage(&gx2w_doneq, &msg,
				OS_MESSAGE_FLAGS_NONE)) { got = 1; break;
		} OSSleepTicks(OSMicrosecondsToTicks(drain_us));
	} if (!got) {
		SysPrintf("[gx2w] worker stall — disabled\n");
		gx2w_killed = 1;
		gx2w_orphan = 1;
		gx2w_pending = 0;
		gx2w_own_sel = -1;
		we_ring_n = 0; we_ring_ovf = 0;
		gx2_x10_drain(&s_x10, 1);
		return;
	}
	gx2w_pending = 0;
	gx2w_done_flag = 0;
	gx2w_tr("drain-got", gx2w_failed);
	vs_sub[gx2w_job.vsel % 3] = gx2w_job.vrg;
	unsigned long long _dw1 = wiiu_tb_now();
	gx2w_t_wait += wiiu_tb_us(_dw1 - _dw0);
	if (gx2wtl_on) {
		wtl_d.valid = 0;
		wtl_d.W = (unsigned)wiiu_tb_us(_dw1 - _dw0);
		wtl_d.J = gx2wtl_w.tot; wtl_d.up = gx2wtl_w.up; wtl_d.rep = gx2wtl_w.rep;
		wtl_d.drs = gx2wtl_w.drs; wtl_d.rec = gx2wtl_w.rec;
		wtl_d.oth = gx2wtl_w.tot > gx2wtl_w.up + gx2wtl_w.rep + gx2wtl_w.rec ?
			    gx2wtl_w.tot - gx2wtl_w.up - gx2wtl_w.rep - gx2wtl_w.rec : 0;
		wtl_d.wake = gx2wtl_w.t_start > gx2wtl_w.t_send ? (unsigned)wiiu_tb_us(gx2wtl_w.t_start - gx2wtl_w.t_send) : 0;
		wtl_d.seen = _dw1 > gx2wtl_w.t_done ? (unsigned)wiiu_tb_us(_dw1 - gx2wtl_w.t_done) : 0;
		wtl_d.Ddl = wtl_d.Drg = wtl_d.rgn = 0;
	}
	gx2_x10_drain(&s_x10, gx2w_failed);
	if (gx2w_failed) {
		gx2w_failed = 0;
		if (gx2wtl_on) { wtl_d.valid = 0; wtl_rerun++; }
		if (gx2_wbfb && gx2w_job.bfb) bfb_serial_fb++;
		we_ring_n = 0; we_ring_ovf = 0;
		rts_hook(RTH_RERUN);
		wcool_streak = 0;
		if (wcool_mode()) gx2w_cooldown = 120;
		else {
			gx2w_cooldown = wcool_next;
			wcool_next = wcool_next * 2 > 120 ? 120 : wcool_next * 2;
		}
		if (stamps_waitable()) {
			OSTime t = set_ts[(gx2w_job.sel ^ 1) & 1];
			if (t && GX2GetRetiredTimeStamp() < t) { GX2WaitTimeStamp(t); sw_rrw++; }
		}
		wiiu_gx2_ctx_drain_reset();
		rep_begin_job(&gx2w_job);
		upload_frame_body(gx2w_job.vram, gx2w_job.sx, gx2w_job.sy,
				  gx2w_job.w, gx2w_job.h);
		if (!gx2w_job.noreplay)
			replay_body(gx2w_job.sx, gx2w_job.sy,
				    gx2w_job.w, gx2w_job.h);
			mskp_rt(0);
		if (g_state > 0 && !fence_disabled()) {
			wiiu_gx2_ctx_drain();
			GX2Flush();
			set_ts[gx2w_job.sel] =
				GX2GetLastSubmittedTimeStamp();
		}
		return;
	}
	if (!wcool_mode() && ++wcool_streak >= 120) { wcool_streak = 0; wcool_next = 2; }
	wiiu_gx2_ctx_drain_reset();
	rep_begin_job(&gx2w_job);
	if (gx2w_dlcmp && gx2w_flag() == 3 && modec_sz[gx2w_job.sel & 1])
		modec_dlcmp(gx2w_job.sel & 1);
	if ((gx2w_nocall || gx2w_dlcmp) && gx2w_flag() == 3)
		modec_sz[gx2w_job.sel & 1] = 0;
	const int _wtl_ringn = we_ring_n, _wtl_dl = gx2w_flag() == 3 && modec_sz[gx2w_job.sel & 1];
	if (gx2w_flag() == 3 && modec_sz[gx2w_job.sel & 1]) {
		gpu_busy_mark(0);
		if (gx2_dlts < 0) gx2_dlts = 0;
		if (gx2_dlts > 0) {
			dlts_collect();
			dlts_c[dlts_k] = OSGetSystemTime();
			dlts_p[dlts_k] = presg_k;
			GX2SampleBottomGPUCycle(&dlts_g[dlts_k][0]);
		}
		GX2CallDisplayList(modec_dl[gx2w_job.sel & 1],
				   modec_sz[gx2w_job.sel & 1]);
		if (gx2_dlts > 0) {
			fw_call_t[gx2w_job.sel & 1] = OSGetSystemTime();
			fw_call_poll[gx2w_job.sel & 1] = gx2w_in_poll;
			GX2SampleBottomGPUCycle(&dlts_g[dlts_k][1]);
			dlts_k = (dlts_k + 1) & 7;
		}
		GX2Flush();
		modec_ts[gx2w_job.sel & 1] = GX2GetLastSubmittedTimeStamp();
		gpu_busy_mark(1);
		modec_sz[gx2w_job.sel & 1] = 0;
		we_ring_n = 0;
	} else {
		if (dfr_job_had) dfr_n_drain++;
		we_drain();
	}
	dfr_job_had = 0;
	gx2w_t_drain += wiiu_tb_us(wiiu_tb_now() - _dw1);
	if (gx2wtl_on) {
		unsigned d = (unsigned)wiiu_tb_us(wiiu_tb_now() - _dw1);
		if (_wtl_dl) wtl_d.Ddl = d ? d : 1; else { wtl_d.Drg = d ? d : 1; wtl_d.rgn = (unsigned)_wtl_ringn; }
		wtl_d.valid = 1;
	}
	po_report("modec");
	if ((++gx2w_n_drain & 63) == 0) {
		SysPrintf("[gx2w] t wait=%llu drain=%llu job=%llu us/f dlmax=%u ringmax=%u\n",
			gx2w_t_wait / 64, gx2w_t_drain / 64, gx2w_t_job / 64,
			gx2w_dlmax, gx2w_ringmax);
		gx2w_dlmax = gx2w_ringmax = 0;
		gx2w_t_wait = gx2w_t_drain = gx2w_t_job = 0;
	}
	if (we_ring_ovf) {
		SysPrintf("[gx2w] ring overflow — partial frame\n");
		we_ring_ovf = 0;
	}
	if (g_state > 0 && !fence_disabled()) {
		wiiu_gx2_ctx_drain();
		GX2Flush();
		set_ts[gx2w_job.sel] = GX2GetLastSubmittedTimeStamp();
		set_t[gx2w_job.sel & 1] = OSGetSystemTime(); set_src[gx2w_job.sel & 1] = 1;
		vs_ts[gx2w_job.vsel % 3] = set_ts[gx2w_job.sel];
		vs_st[gx2w_job.vsel % 3] = gx2w_job.vrg;
	}
	gx2w_tr("drain-end", we_ring_n);
	if (gx2w_trace > 0) gx2w_trace--;
}
void wiiu_gx2w_drain(void) { gx2w_drain_locked(); }
static int gx2w_npoll, gx2w_npoll_hit;
static unsigned long long gx2w_poll_us;
void wiiu_gx2w_poll(void)
{
	GT_GUARD();
	static int en = -1;
	if (!gx2w_pending || !gx2w_done_flag) return;
	if (en < 0) {
		en = 1;
		SysPrintf("[gx2w] early drain %s\n", en ? "on" : "off");
	}
	if (!en || gx2_modeb() || we_cap()) return;
	if (wiiu_backgrounded || wiiu_os_quit || wiiu_exiting) return;
	gx2w_npoll_hit++;
	unsigned long long _q0 = wiiu_tb_now();
	V1S_CTX_RESET();
	GX2SetContextState(o_ctx ? o_ctx : NULL);
	wiiu_gx2_ctx_drain_reset();
	gx2w_in_poll = 1;
	gx2w_drain_locked();
	gx2w_in_poll = 0;
	gx2w_poll_us += wiiu_tb_us(wiiu_tb_now() - _q0);
	if ((++gx2w_npoll & 255) == 0)
		SysPrintf("[gx2w] early drains %d\n", gx2w_npoll_hit);
}

static void fbmem1_release_export(void)
{
	if (wm1_cb) { winmem1_putback(); wm1_state = 1;
		{ extern void wiiu_log_send(const char *); wiiu_log_send("[gx2gpu] winmem1 release: window buffer back in MEM2\n"); } }
	if (!(o_fb_m1 && g_state > 0)) return;
	{
		extern int wiiu_gx2gpu_export_vram(void);
		wiiu_gx2_ctx_drain();
		GX2Flush();
		uint32_t ts = GX2GetLastSubmittedTimeStamp();
		unsigned long long t0 = wiiu_tb_now();
		while (GX2GetRetiredTimeStamp() < ts && wiiu_tb_ms(wiiu_tb_now() - t0) < 1500)
			OSSleepTicks(OSMillisecondsToTicks(1));
		int ok = GX2GetRetiredTimeStamp() >= ts;
		int ex = 0;
		unsigned long long tc = wiiu_tb_now();
		if (ok && o_fb_bak) {
			DCInvalidateRange(o_fb.surface.image, o_fb.surface.imageSize);
			memcpy(o_fb_bak, o_fb.surface.image, o_fb.surface.imageSize);
			o_fb_restore = 1; ex = 2;
		} else if (ok) {
			ex = wiiu_gx2gpu_export_vram();
		}
		unsigned copy_ms = (unsigned)wiiu_tb_ms(wiiu_tb_now() - tc);
		o_fb_m1_lost = 1;
		{ extern void wiiu_log_send(const char *); char b[112];
		  snprintf(b, sizeof b, "[gx2gpu] fbmem1 release: pipe %s, %s (%u ms), o_fb block lost with the heap\n",
			   ok ? "retired" : "NOT retired", ex == 2 ? "o_fb backed up" : ex ? "exported" : "no copy", copy_ms);
		  wiiu_log_send(b); }
	}
}
void wiiu_gx2w_quiesce(void)
{
	gx2w_trace = 8;
	gx2w_tr("quiesce-begin", gx2w_pending);
	if (gx2w_thr) {
		extern void wiiu_log_send(const char *);
		char b[96];
		snprintf(b, sizeof b, "[wtr] worker prio=%d attr=0x%x state=%d\n",
			 (int)OSGetThreadPriority(gx2w_thr),
			 (unsigned)gx2w_thr->attr, (int)gx2w_thr->state);
		wiiu_log_send(b); wiiu_log_send(b);
	}
	gx2w_prepared = 0;
	gx2w_drain_locked();
	gx2w_tr("quiesce-end", gx2w_pending);
	fbmem1_release_export();
}
int wiiu_gx2w_own_cur(void) { return gx2w_own_sel == gx2_bufsel; }

void wiiu_gx2w_discard(void)
{
	if (!gx2w_pending) return;
	OSMessage msg;
	int got = 0;
	for (int i = 0; i < 100; i++) {
		if (OSReceiveMessage(&gx2w_doneq, &msg,
				OS_MESSAGE_FLAGS_NONE)) {
			got = 1; break;
		}
		OSSleepTicks(OSMillisecondsToTicks(5));
	}
	if (!got) {
		SysPrintf("[gx2w] discard stall — disabled\n");
		gx2w_killed = 1;
		gx2w_orphan = 1;
	}
	gx2w_pending = 0;
	we_ring_n = 0;
}

static int gx2w_needs_stage(const RepJob *j)
{
	if (o_stage_t.surface.image) return 0;
	for (int o = 0; o < j->nops; o++)
		if (j->ops[o].kind == 2) return 1;
	return 0;
}

static void gx2w_snap_take(uint16_t *dst)
{
	extern unsigned short *psxVuw;
	DCFlushRange(psxVuw, sizeof dr_snap);
	DCInvalidateRange(dst, sizeof dr_snap);
	{ DMAETimeStamp _sts = DMAECopyMem(dst, psxVuw,
			sizeof dr_snap >> 2, DMAE_SWAP_NONE);
	  DMAEWaitDone(_sts); }
	DCInvalidateRange(dst, sizeof dr_snap);
}
int wiiu_gx2w_post(int sx, int sy, int w, int h, int noreplay)
{
	GT_GUARD();
	extern unsigned short *psxVuw;
	static int nr = -1;
	if (nr < 0) {
		extern int wiiu_cfg_has(const char *);
		nr = wiiu_cfg_has("gx2_noreplay") ? 1 : 0;
	}
	noreplay |= nr;
	unsigned long long _p0 = wiiu_tb_now();
	uint16_t *snap_dst = dr_snap;
	int snap_ahead = 0;
	unsigned long long _sa = 0;
	{ static int sa_on = -1;
	  if (sa_on < 0) {
		sa_on = 1;
		SysPrintf("[gx2w] snapshot ahead of the wait on\n");
	  }
	  if (sa_on && !gx2_modeb() && gx2w_started && gx2w_pending && gx2w_cooldown <= 0 && gx2w_usable()) {
		snap_dst = gx2w_job.vram == dr_snap ? dr_snap2 : dr_snap;
		gx2w_snap_take(snap_dst);
		snap_ahead = 1;
		_sa = wiiu_tb_now() - _p0;
	  } }
	gx2w_drain_locked();
	unsigned long long _p1 = wiiu_tb_now();
	if (!gx2w_usable() || gx2w_cooldown > 0) {
		if (gx2w_cooldown > 0) { gx2w_cooldown--; wcool_cool_rep++; }
		gx2w_own_sel = -1;
		wtl_prev_end = 0;
		return 0;
	}
	if (!gx2w_started) {
		OSInitMessageQueue(&gx2w_jobq, gx2w_jobbuf, 4);
		OSInitMessageQueue(&gx2w_doneq, gx2w_donebuf, 4);
		int wcore = wiiu_gx2w_core();
		{ extern int wiiu_cfg_has(const char *);
		  gx2w_stalltest = 0; gx2wtl_on = 0; gx2w_stageord = 0; gx2w_nocall = 0;
		  po_cfg();
		  gx2_wflush = 0; gx2w_dlcmp = 0;
		}
		if (gx2w_flag() == 3)
			for (int t = 0; t < 2; t++)
				if (!modec_dl[t]) {
					{ uint32_t nd, T = RTP_DL(t);
					  modec_dl[t] = rtplace_alloc(t ? "dl1" : "dl0", MODEC_DL_BYTES, 0x100, T, 0, &nd);
					  if (modec_dl[t]) modec_dl[t] += nd;
					  }
					if (modec_dl[t]) {
						memset(modec_dl[t], 0, MODEC_DL_BYTES);
						DCFlushRange(modec_dl[t], MODEC_DL_BYTES);
					}
				}
		if (!OSCreateThread(&gx2w_thread, gx2w_main, 0, NULL,
				gx2w_stack + sizeof gx2w_stack,
				sizeof gx2w_stack, 8,
				wcore == 0 ? OS_THREAD_ATTRIB_AFFINITY_CPU0
					   : OS_THREAD_ATTRIB_AFFINITY_CPU2)) {
			SysPrintf("[gx2w] thread spawn failed\n");
			return 0;
		}
		gx2w_thr = &gx2w_thread;
		OSResumeThread(&gx2w_thread);
		gx2w_started = 1;
		SysPrintf("[gx2w] worker on core%d up\n", wcore);
	}
	gx2w_drain_locked();
	gx2w_job.ops = gx2_ops;      gx2w_job.nops = gx2_nops;
	gx2w_job.cov = gx2_cov;      gx2w_job.ncov = gx2_ncov;
	gx2w_job.snap = gx2_cpy_snap; gx2w_job.cpy_len = gx2_cpy_len;
	gx2w_job.msk = gx2_msk_bits; gx2w_job.msk_len = gx2_msk_len;
	gx2w_job.xy = gx2_xy; gx2w_job.col = gx2_col;
	gx2w_job.uv = gx2_uv; gx2w_job.idx = gx2_idx;
	gx2w_job.qd = gx2_qd; gx2w_job.qs = gx2_qs;
	gx2w_job.nv = gx2_nv; gx2w_job.ni = gx2_ni; gx2w_job.ndrop = gx2_ndrop; gx2w_job.sel = gx2_bufsel;
	gx2w_job.vsel = gx2_vsel; gx2w_job.vrg = vs_rg[gx2_vsel % 3]; gx2w_job.sx = sx; gx2w_job.sy = sy;
	gx2w_job.w = w; gx2w_job.h = h; gx2w_job.noreplay = noreplay;
	{ extern int gx2_bfb_rec; gx2w_job.bfb = gx2_bfb_rec && gx2_blendfb > 0; }
	if (gx2w_needs_stage(&gx2w_job)) { gx2w_own_sel = -1; return 0; }
	gx2w_job.vram = snap_dst;
	gx2_set_wait(gx2w_job.sel);
	if (sw_ser_pend) {
		static int nostg = -1;
		if (nostg < 0) nostg = 0;
		if (!nostg && sw_stgho_need(gx2w_job.sel)) sw_stgho++;
	}
	unsigned long long _p2 = wiiu_tb_now();
	if (!snap_ahead) gx2w_snap_take(snap_dst);
	unsigned long long _p3 = wiiu_tb_now();
	const unsigned long long _snap_tb = snap_ahead ? _sa : _p3 - _p2;
	{ static unsigned long long a1, a2, a3; static unsigned pn;
	  a1 += wiiu_tb_us(_p1 - _p0 - _sa); a2 += wiiu_tb_us(_p2 - _p1);
	  a3 += wiiu_tb_us(_snap_tb);
	  if ((++pn & 63) == 0) {
		SysPrintf("[gx2w] post drain=%llu mid=%llu snap=%llu poll=%llu us/f\n",
			a1 / 64, a2 / 64, a3 / 64, gx2w_poll_us / 64);
		a1 = a2 = a3 = 0; gx2w_poll_us = 0;
	  } }
	we_ring_n = 0; we_ring_ovf = 0;
	if (gx2_modeb()) {
		gx2w_prepared = 1;
		gx2w_own_sel = gx2w_job.sel;
		return 1;
	}
	if (gx2w_flag() == 3 && modec_ts[gx2w_job.sel & 1] &&
	    GX2GetRetiredTimeStamp() < modec_ts[gx2w_job.sel & 1]) {
		static int nw;
		if (nw++ < 8)
			SysPrintf("[modec] waiting for DL[%d] retire before re-record\n",
				  gx2w_job.sel & 1);
		GX2WaitTimeStamp(modec_ts[gx2w_job.sel & 1]);
	}
	gx2w_tr("post", gx2w_job.sel);
	if (gx2wtl_on) gx2wtl_w.t_send = wiiu_tb_now();
	{   OSMessage m;
	    m.message = &gx2w_job;
	    OSSendMessage(&gx2w_jobq, &m, 0); }
	gx2w_pending = 1;
	gx2w_own_sel = gx2w_job.sel;
	if (gx2wtl_on) wtl_row(_p0, wiiu_tb_us(_snap_tb), wiiu_tb_now(), snap_ahead);
	return 1;
}
void wiiu_gx2w_commit(void)
{
	GT_GUARD();
	if (!gx2w_prepared) return;
	GX2DrawDone();
	gx2w_prepared = 0;
	{   OSMessage m;
	    m.message = &gx2w_job;
	    OSSendMessage(&gx2w_jobq, &m, 0); }
	gx2w_pending = 1;
}

void wiiu_gx2gpu_replay_ops(int src_x, int src_y, int w, int h)
{
	po_cfg();
	po_report("serial");
	gx2_set_wait(gx2_bufsel);
	if (gx2w_orphan_busy()) return;
	gpu_busy_mark(0);
	rep_begin();
	replay_body(src_x, src_y, w, h);
	mskp_rt(0);
	gpu_busy_mark(1);
}
static int sw_on = -1;
static unsigned sw_waits, sw_checks;
static int sw_any;
static int sw_bx0, sw_by0, sw_bx1, sw_by1;
static void sw_reset(void) { sw_any = 0; }
static void sw_add1(int x0, int y0, int x1, int y1)
{
	if (y0 < 0) y0 = 0; if (y1 > VRAM_H) y1 = VRAM_H;
	if (x0 < 0) x0 = 0; if (x1 > VRAM_W) x1 = VRAM_W;
	if (x1 <= x0 || y1 <= y0) return;
	if (!sw_any) { sw_bx0 = x0; sw_by0 = y0; sw_bx1 = x1; sw_by1 = y1; }
	else { if (x0 < sw_bx0) sw_bx0 = x0; if (y0 < sw_by0) sw_by0 = y0; if (x1 > sw_bx1) sw_bx1 = x1; if (y1 > sw_by1) sw_by1 = y1; }
	sw_any = 1;
}
static void sw_add(int x0, int y0, int x1, int y1)
{
	sw_add1(x0, y0, x1, y1);
	if (x1 > VRAM_W) sw_add1(0, y0, x1 - VRAM_W, y1);
}
static int sw_hit(int x0, int y0, int x1, int y1)
{
	if (!sw_any) return 0;
	if (y0 < 0) y0 = 0; if (y1 > VRAM_H) y1 = VRAM_H;
	if (x0 < 0) x0 = 0; if (x1 > VRAM_W) x1 = VRAM_W;
	if (x1 <= x0 || y1 <= y0) return 0;
	return x0 < sw_bx1 && x1 > sw_bx0 && y0 < sw_by1 && y1 > sw_by0;
}
static void sw_add_op(const GX2Op *op)
{
	if (!op->tex) return;
	uint32_t woff = op->page_off >> 1;
	int pgx = woff & 1023, pgy = woff >> 10;
	int clx = op->clutP & 1023, cly = op->clutP >> 10;
	int pw = op->bpp == 0 ? 64 : op->bpp == 1 ? 128 : 256;
	sw_add(pgx, pgy, pgx + pw, pgy + 256);
	if (op->bpp == 0) sw_add(clx, cly, clx + 16, cly + 1);
	else if (op->bpp == 1) sw_add(clx, cly, clx + 256, cly + 1);
}
static int sw_need(int x0, int y0, int x1, int y1)
{
	if (sw_on < 0) { sw_on = 1; SysPrintf("[gx2gpu] stage wait on\n"); }
	if (!sw_on) return 0;
	if (we_marshal() && gx2w_flag() != 3) return 0;
	sw_checks++;
	return sw_hit(x0, y0, x1, y1);
}
static void sw_wait(void) { GX2DrawDone(); sw_waits++; sw_reset(); }
static inline void rtord_fl_verify(int buf, int i0, int i1);
static int *sw_dfr[6];
static unsigned sw_same, sw_big;
static void dfr_buf(int buf, int i0, int i1, float **p, unsigned *k, unsigned *kb)
{
	if (buf == 0) { *p = PRMB(o_sprm, 12) + i0 * 12; *k = 48; *kb = 12; }
	else if (buf == 1) { *p = PRMB(o_prm, 50) + i0 * 50; *k = 200; *kb = 50; }
	else { *p = PRMB(o_prm2, 50) + i0 * 50; *k = 200; *kb = 50; }
	(void)i1;
}
static void dfr_flush(int buf, int i0, int i1)
{
	float *p; unsigned k, kb;
	rtord_fl_verify(buf, i0, i1);
	dfr_buf(buf, i0, i1, &p, &k, &kb);
	if (!gx2_nodfrinv && we_marshal()) {
		uint32_t sz;
		if (!attrinv_size((long long)(i1 - i0), k, &sz) || !p) { attr_inv_bad(__LINE__, (long long)(i1 - i0), k, (uintptr_t)p); return; }
		uintptr_t a = (uintptr_t)p & ~31u, e = ((uintptr_t)p + sz + 31u) & ~31u;
		DCFlushRange((void *)a, (uint32_t)(e - a));
		GX2Invalidate(GX2_INVALIDATE_MODE_ATTRIBUTE_BUFFER, (void *)p, sz);
		dfr_n_ranges++; dfr_bytes += sz;
	} else
		attr_flush_inv_xk(p, (i1 - i0), k);
}
static void sw_flush_attrs(void)
{
	if (sw_dfr[0]) {
		int any = 0;
		for (int b = 0; b < 3; b++)
			if (*sw_dfr[2 * b] >= 0) { dfr_flush(b, *sw_dfr[2 * b], *sw_dfr[2 * b + 1]); *sw_dfr[2 * b] = -1; any = 1; }
		if (any) dfr_n_mid++;
	}
}
static void sw_flush_wait(void)
{
	sw_flush_attrs();
	sw_wait();
}
static int sw_gpu = -1;
static GX2Surface sw_stg;
static int sw_stg_row;
static int sw_wk_hi[2];
static void sw_serwk_wait(int r0, int r1)
{
	int half = (int)sw_stg.height / 2;
	for (int k = 0; k < 2; k++) {
		if (!(r0 < sw_wk_hi[k] && r1 > k * half)) continue;
		if (stamps_waitable() && set_ts[k] && GX2GetRetiredTimeStamp() < set_ts[k]) { GX2WaitTimeStamp(set_ts[k]); sw_serwk++; }
		sw_wk_hi[k] = 0;
	}
}
static int sw_stgho_need(int sel)
{
	if (!stamps_waitable()) return 0;
	OSTime t = set_ts[0] > set_ts[1] ? set_ts[0] : set_ts[1];
	if (!t || GX2GetRetiredTimeStamp() >= t || sw_ser_hi <= 0) { sw_ser_pend = 0; sw_ser_lo = 0x7fffffff; sw_ser_hi = 0; return 0; }
	int half = (int)sw_stg.height / 2, base = (sel & 1) * half;
	if (sw_ser_lo >= base + half || sw_ser_hi <= base) return 0;
	GX2WaitTimeStamp(t);
	sw_ser_pend = 0; sw_ser_lo = 0x7fffffff; sw_ser_hi = 0;
	return 1;
}
static unsigned sw_gcopies;
int sw_gpu_pend;
static int sw_px0, sw_py0, sw_px1, sw_py1;
static unsigned sw_wk_ovf, sw_wk_big, sw_wk_vcpend;
static void sw_gpu_copy(GX2Surface *dst, GX2Rect *r, GX2Point *pt)
{
	wiiu_gx2_ctx_drain();
	GX2CopySurfaceEx(&sw_stg, 0, 0, dst, 0, 0, 1, r, pt);
	{ uint32_t row = dst->pitch * 2;
	  GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER | GX2_INVALIDATE_MODE_TEXTURE,
			(uint8_t *)dst->image + (size_t)pt->y * row, (uint32_t)(r->bottom - r->top) * row); }
	V1S_CTX_RESET();
	GX2SetContextState(o_ctx ? o_ctx : NULL);
}
static void stg_cfg(void)
{
	if (stg_cfg_done) return;
	stg_cfg_done = 1;
}
static int sw_stg_ready(void)
{
	if (sw_gpu < 0) {
		stg_cfg();
		static const int rows[2] = { SW_STG_ROWS, 0 };
		int k, used = -1;
		for (k = stg_force1168 ? 1 : 0; k < 2 && !sw_stg.image; k++) {
			sw_stg = g_vram[0].surface;
			sw_stg.image = NULL;
			if (rows[k]) { sw_stg.height = rows[k]; sw_stg.imageSize = 0; GX2CalcSurfaceSizeAndAlignment(&sw_stg); }
			sw_stg.image = memalign(sw_stg.alignment > 256 ? sw_stg.alignment : 256, sw_stg.imageSize);
			used = k;
		}
		sw_gpu = sw_stg.image != NULL;
		SysPrintf("[gx2gpu] staging %s (%u rows, %u KB)%s\n", sw_gpu ? "GPU-ordered copy" : "CPU wait (no memory for the staging surface)",
			  (unsigned)sw_stg.height, (unsigned)(sw_stg.imageSize >> 10),
			  (sw_gpu && used == 1) ? (stg_force1168 ? " FORCED 1168 rows (gx2stgrows)" : " FALLBACK 1168 rows: the 4096-row allocation failed") : "");
	}
	return sw_gpu;
}
static int sw_gpu_avail(void)
{
	if (gx2_on_cemu < 0) gx2_on_cemu = (OSGetCodegenCore() == 0);
	return !gx2_on_cemu && sw_gpu != 0;
}
#define stgt_tick() ((void)0)
static int sw_gpu_stage(int x0, int y0, int x1, int y1, const uint16_t *src, int sstride)
{
	if (gx2_on_cemu < 0)
		gx2_on_cemu = (OSGetCodegenCore() == 0);
	if (gx2_on_cemu)
		return 0;
	GX2Surface *sf = &g_vram[rep_sel].surface;
	int h = y1 - y0;
	const int wk = we_marshal();
	if (wk) {
		int half = (int)sw_stg.height / 2, base = (gx2w_job.sel & 1) * half;
		if (sw_stg_row < base || sw_stg_row > base + half) sw_stg_row = base;
		if (sw_stg_row + h > base + half) {
			sw_wk_ovf++;
			return 0;
		}
	} else if (sw_stg_row + h > (int)sw_stg.height) {
		sw_flush_wait();
		sw_stg_row = 0;
		sw_ser_lo = 0x7fffffff; sw_ser_hi = 0;
		sw_wk_hi[0] = sw_wk_hi[1] = 0;
	}
	if (!wk) sw_serwk_wait(sw_stg_row, sw_stg_row + h);
	uint8_t *d = (uint8_t *)sw_stg.image;
	uint32_t drow = sw_stg.pitch * 2;
	size_t n = (size_t)(x1 - x0) * 2;
	if (!(wk && stg_nocpy)) {
		for (int y = 0; y < h; y++)
			memcpy(d + (size_t)(sw_stg_row + y) * drow, src + (size_t)(y0 + y) * sstride + x0, n);
		for (int y = 0; y < h; y++)
			DCFlushRange(d + (size_t)(sw_stg_row + y) * drow, n);
	}
	if (wk) {
		sw_flush_attrs();
		we_ent_t *e = we_ent(WE_GCOPY);
		if (!e) return 0;
		e->av[0] = (uint32_t)sf; e->av[1] = 0; e->av[2] = (uint32_t)sw_stg_row;
		e->av[3] = (uint32_t)(x1 - x0); e->av[4] = (uint32_t)(sw_stg_row + h);
		e->av[5] = (uint32_t)x0; e->av[6] = (uint32_t)y0;
		if (sw_stg_row + h > sw_wk_hi[gx2w_job.sel & 1]) sw_wk_hi[gx2w_job.sel & 1] = sw_stg_row + h;
		GX2SetColorBuffer(&o_fb, GX2_RENDER_TARGET_0);
		GX2SetColorBuffer(OP_RT1(), GX2_RENDER_TARGET_1);
		mskp_rt(mskp_on);
		GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires, VRAM_H * gx2_vres, 0.0f, 1.0f);
		opsc_dirty();
		sw_stg_row += h;
		sw_gcopies++;
		if (!sw_gpu_pend) { sw_px0 = x0; sw_py0 = y0; sw_px1 = x1; sw_py1 = y1; sw_gpu_pend = 1; }
		else { if (x0 < sw_px0) sw_px0 = x0; if (y0 < sw_py0) sw_py0 = y0; if (x1 > sw_px1) sw_px1 = x1; if (y1 > sw_py1) sw_py1 = y1; }
		return 1;
	}
	{ uint8_t *bd = (uint8_t *)sf->image + (size_t)y0 * (sf->pitch * 2) + (size_t)x0 * 2;
	  size_t bn = (size_t)(h - 1) * (sf->pitch * 2) + n;
	  DCFlushRange(bd, bn); DCInvalidateRange(bd, bn); }
	GX2Rect r = { 0, sw_stg_row, x1 - x0, sw_stg_row + h };
	GX2Point pt = { x0, y0 };
	sw_ser_pend = 1;
	if (sw_stg_row < sw_ser_lo) sw_ser_lo = sw_stg_row;
	if (sw_stg_row + h > sw_ser_hi) sw_ser_hi = sw_stg_row + h;
	sw_flush_attrs();
	sw_gpu_copy(sf, &r, &pt);
	GX2SetColorBuffer(&o_fb, GX2_RENDER_TARGET_0);
	GX2SetColorBuffer(OP_RT1(), GX2_RENDER_TARGET_1);
	mskp_rt(mskp_on);
	GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires, VRAM_H * gx2_vres, 0.0f, 1.0f);
	opsc_dirty();
	sw_stg_row += h;
	sw_gcopies++;
	if (!sw_gpu_pend) { sw_px0 = x0; sw_py0 = y0; sw_px1 = x1; sw_py1 = y1; sw_gpu_pend = 1; }
	else { if (x0 < sw_px0) sw_px0 = x0; if (y0 < sw_py0) sw_py0 = y0; if (x1 > sw_px1) sw_px1 = x1; if (y1 > sw_py1) sw_py1 = y1; }
	return 1;
}
static void sw_gpu_settle(void)
{
	if (!sw_gpu_pend) return;
	sw_flush_wait();
	GX2Surface *sf = &g_vram[rep_sel].surface;
	uint32_t drow = sf->pitch * 2;
	DCInvalidateRange((uint8_t *)sf->image + (size_t)sw_py0 * drow, (size_t)(sw_py1 - sw_py0) * drow);
	sw_gpu_pend = 0;
}
static int sw_stage_check(int x0, int y0, int x1, int y1, const uint16_t *src, int sstride)
{
	int ix0 = x0, iy0 = y0, ix1 = x1, iy1 = y1;
	int over_pend = sw_gpu_pend && x0 < sw_px1 && x1 > sw_px0 && y0 < sw_py1 && y1 > sw_py0;
	if (!sw_hit(x0, y0, x1, y1) && !over_pend) return 0;
	sw_checks++;
	if (sw_gpu_avail()) sw_stg_ready();
	const int wk = we_marshal();
	if ((x1 - x0) * (y1 - y0) > 16384) {
		if (wk) { sw_wk_big++; return 0; }
		sw_big++; sw_flush_wait(); return 1; }
	if (wk) return sw_gpu ? 2 : 0;
	const GX2Surface *sf = &g_vram[rep_sel].surface;
	const uint8_t *d = (const uint8_t *)sf->image;
	uint32_t drow = sf->pitch * 2;
	size_t n = (size_t)(ix1 - ix0) * 2;
	if (!sw_gpu_pend)
		for (int y = iy0; y < iy1; y++)
			if (memcmp(d + (size_t)y * drow + (size_t)ix0 * 2, src + (size_t)y * sstride + ix0, n))
				goto differ;
	if (!sw_gpu_pend) { sw_same++; return 0; }
differ:
	if (sw_gpu) return 2;
	sw_flush_wait();
	return 1;
}
static int gx2_rtord = -1, gx2_rtordnopin;
static rtord_t rtord_ctx[3];
static int rtord_chkf_c[3];
static int rtord_injf_arm_c[3];
#define rtord_chkf rtord_chkf_c[OSGetCoreId() % 3]
#define rtord_injf_arm rtord_injf_arm_c[OSGetCoreId() % 3]
static int rtord_fl_rc[3][3][RTORD_MAXOPS][2], rtord_fl_nc[3][3];
#define rtord_fl_r rtord_fl_rc[OSGetCoreId() % 3]
#define rtord_fl_n rtord_fl_nc[OSGetCoreId() % 3]
static struct {
	unsigned sets, applied, off_diag, ops, windows, moved, levels, levels_max, nwnear, fbq_unpin, sync_e, sync_s, split_g;
	unsigned bar[RB_N];
	unsigned shn, sh_in, sh_new;
	unsigned chk_n, chk_viol, flush_viol, inj_done, injf_done, inj_none;
	unsigned fl_chkrep, fl_dfr, fl_rec, fl_vc, fl_vcn;
	unsigned long long ph[3][14];
	unsigned drawn;
	unsigned long long ticks_pre[3], ticks_diag[3];
	unsigned napp[3];
} rto_st;
static unsigned rto_snap_e, rto_snap_s;
static int rto_last_app;
static int gx2_rtgate = -1, gx2_rtgateflip;
static rtgate_t rtg_g;
static int rtg_pend = -1;
static int rtg_prevn;
static unsigned rtg_snap, rtg_snap_all, rtg_flip;
static unsigned long long rtg_t0;
static struct {
	unsigned noblend, on, off_gate, probe, probe_n, to_on, to_off, hist[5];
	unsigned n_off, n_probe, n_on, n_err, n_dec, ln_on, ln_off;
	unsigned long long sum_off, sum_probe, sum_on, all_off, all_on, err16, pred_save16, pred_cost, loop_on, loop_off;
} rtg_st;
static void rtgate_reset(void)
{
	memset(&rtg_g, 0, sizeof rtg_g);
	rtg_pend = -1; rtg_prevn = 0; rtg_flip = 0;
}
static void rtgate_lost(int kind)
{
	if (kind == RTG_PROBE_N) { rtg_g.lastn = rtg_prevn; rtg_g.since = RTGATE_PERIOD - 1; }
	else if (kind == RTG_PROBE) rtg_g.since = RTGATE_PERIOD - 1;
}
static void rtord_gate_end(int applied)
{
	const int kind = rtg_pend;
	if (kind < 0) return;
	rtg_pend = -1;
	if (gx2w_failed) { rtgate_lost(kind); return; }
	const unsigned d = rts_n_dstb - rtg_snap, da = rts_n - rtg_snap_all;
	const unsigned long long lu = wiiu_tb_us(wiiu_tb_now() - rtg_t0);
	if (applied) { rtg_st.sum_on += d; rtg_st.n_on++; rtg_st.all_on += da; rtg_st.loop_on += lu; rtg_st.ln_on++; return; }
	rtg_st.loop_off += lu; rtg_st.ln_off++; rtg_st.all_off += da;
	rtg_st.hist[d < 4 ? 0 : d < 16 ? 1 : d < 64 ? 2 : d < 256 ? 3 : 4]++;
	rtgate_t *const g = &rtg_g;
	if (kind == RTG_OFF) { rtg_st.sum_off += d; rtg_st.n_off++; }
	else {
		rtg_st.sum_probe += d; rtg_st.n_probe++;
		if (g->have) { const int e = (int)(d * 16u) - (int)g->ema16; rtg_st.err16 += (unsigned)(e < 0 ? -e : e); rtg_st.n_err++; }
	}
	if (gx2_rtgateflip) return;
	const int t = rtgate_sample_k(g, rep_nops, d, kind);
	if (t > 0) rtg_st.to_on++; else if (t < 0) rtg_st.to_off++;
}
static void rtgate_print(void)
{
	const unsigned no = rtg_st.n_off ? rtg_st.n_off : 1, na = rtg_st.n_on ? rtg_st.n_on : 1, ne = rtg_st.n_err ? rtg_st.n_err : 1;
	const unsigned nd = rtg_st.n_dec ? rtg_st.n_dec : 1, nl = rtg_st.ln_on ? rtg_st.ln_on : 1, nf = rtg_st.ln_off ? rtg_st.ln_off : 1;
	const double spr = rtg_st.n_probe ? (double)rtg_st.sum_probe / rtg_st.n_probe : 0.0, sa = (double)rtg_st.sum_on / na;
	SysPrintf("[rtgate] sets=%u noblend=%u on=%u off_gate=%u probe=%u probe_n=%u to_on=%u to_off=%u state=%d ema=%.1f hist(S_in)=%u/%u/%u/%u/%u(0-3/4-15/16-63/64-255/256+) flip=%d (per 600 replays)\n",
		  rto_st.sets, rtg_st.noblend, rtg_st.on, rtg_st.off_gate, rtg_st.probe, rtg_st.probe_n, rtg_st.to_on, rtg_st.to_off,
		  rtg_g.on, (double)rtg_g.ema16 / 16.0,
		  rtg_st.hist[0], rtg_st.hist[1], rtg_st.hist[2], rtg_st.hist[3], rtg_st.hist[4], gx2_rtgateflip > 0);
	SysPrintf("[rtgate] sin_off=%.1f(n=%u) sin_probe=%.1f(n=%u) sr_on=%.1f(n=%u) all_off=%.1f all_on=%.1f ema_err=%.1f pred_save_us=%.0f act_save_us=%.0f pred_cost_us=%.0f loop_on=%llu(n=%u) loop_off=%llu(n=%u) (us per replay; sin = dstb syncs)\n",
		  (double)rtg_st.sum_off / no, rtg_st.n_off, spr, rtg_st.n_probe, sa, rtg_st.n_on,
		  (double)rtg_st.all_off / nf, (double)rtg_st.all_on / na, (double)rtg_st.err16 / 16.0 / ne,
		  (double)rtg_st.pred_save16 * 9.6 / 16.0 / nd, rtg_st.n_probe && rtg_st.n_on ? (spr - sa) * 9.6 : 0.0, (double)rtg_st.pred_cost / nd,
		  rtg_st.loop_on / nl, rtg_st.ln_on, rtg_st.loop_off / nf, rtg_st.ln_off);
	memset(&rtg_st, 0, sizeof rtg_st);
}
static void rtord_init(void)
{
	gx2_rtord = 1;
	gx2_rtgate = 1;
	rtgate_reset();
	SysPrintf("[rtgate] on | ON 1000S>=%d+%dn OFF 1000S<%d+%dn probe 1/%d ema 1/4\n", RTGATE_ON_A, RTGATE_ON_B, RTGATE_OFF_A, RTGATE_OFF_B, RTGATE_PERIOD);
	SysPrintf("[rtord] option R (replay ops in dependency-level order, tile 16x16, margin = bias): on\n");
}
static inline int rtord_merge_ok(const GX2Op *a, const GX2Op *b)
{
	return a->kind == 0 && b->kind == 0 && !(a->mflags & 1024) && (a->blend == 0 || !rep_bfb) &&
	       b->tex == a->tex && b->blend == a->blend && b->page_off == a->page_off && b->tw == a->tw && b->bpp == a->bpp &&
	       b->clutP == a->clutP && b->cw == a->cw && b->ch == a->ch && b->dx == a->dx && b->dy == a->dy && b->mflags == a->mflags;
}
static inline void rtord_idxrange(const uint16_t *p, int n, int *plo, int *phi)
{
	unsigned lo = 0xffffu, hi = 0;
	int k = 0;
	for (; k + 16 <= n; k += 16) {
		__builtin_prefetch(p + k + 64);
		for (int j = 0; j < 16; j++) { const unsigned ix = p[k + j]; if (ix < lo) lo = ix; if (ix > hi) hi = ix; }
	}
	for (; k < n; k++) { const unsigned ix = p[k]; if (ix < lo) lo = ix; if (ix > hi) hi = ix; }
	*plo = (int)lo; *phi = (int)hi;
}
static inline void rtord_pad(int *r, int pad)
{
	r[0] -= pad; r[1] -= pad; r[2] += pad; r[3] += pad;
	if (r[0] < 0) r[0] = 0;
	if (r[1] < 0) r[1] = 0;
	if (r[2] > VRAM_W) r[2] = VRAM_W;
	if (r[3] > VRAM_H) r[3] = VRAM_H;
}
static void rtord_sync_acct(void)
{
	if (rto_last_app) { rto_st.sync_e += rts_n_dstb - rto_snap_e; rto_st.sync_s += rts_n_dstb_skip - rto_snap_s; }
	rto_snap_e = rts_n_dstb; rto_snap_s = rts_n_dstb_skip; rto_last_app = 0;
}
static rtord_t *rtord_prepass(void)
{
	if (gx2_rtord < 0) rtord_init();
	rtord_sync_acct();
	rto_st.sets++;
	rtord_chkf = 0; rtord_injf_arm = 0;
	if (gx2_rtord <= 0 || !rep_bfb || rep_nops < 3 || rep_nops > RTORD_MAXOPS) return NULL;
	if (gx2_skip_cnt > 0 || gx2_trisplit > 0 || gx2_chunk > 0 || gx2_imm > 0 || gx2_noidx > 0 || gx2_preval > 0 || gx2_yswap > 0 ||
	    o_pr_armed > 0 || bfbp_act || gx2_fbquad <= 0 || gx2_nofb > 0) { rto_st.off_diag++; return NULL; }
	{ int nb = 0; for (int o = 0; o < rep_nops && !nb; o++) nb = rep_ops[o].kind == 0 && rep_ops[o].blend != 0; if (!nb) { rtg_st.noblend++; return NULL; } }
	if (gx2_rtgate > 0) {
		rtg_prevn = rtg_g.lastn;
		const int kind = gx2_rtgateflip ? ((rtg_flip++ & 1) ? RTG_APPLY : RTG_OFF) : rtgate_decide(&rtg_g, rep_nops);
		rtg_st.n_dec++; rtg_st.pred_save16 += rtg_g.ema16; rtg_st.pred_cost += 275u + (unsigned)(rep_nops * 13 / 10);
		if (kind != RTG_APPLY) {
			if (kind == RTG_OFF) rtg_st.off_gate++; else if (kind == RTG_PROBE) rtg_st.probe++; else rtg_st.probe_n++;
			rtg_pend = kind; rtg_snap = rts_n_dstb; rtg_snap_all = rts_n; rtg_t0 = wiiu_tb_now();
			return NULL;
		}
	}
	rtg_st.on++;
	const unsigned long long t0 = wiiu_tb_now();
	unsigned long long pa = 0, pb = 0, pc = 0, pd = 0;
	const int core = OSGetCoreId() % 3;
	rtord_t *const c = &rtord_ctx[core];
	const int n = rep_nops;
	c->n = n; c->margin = bias_on() ? 1 : 0; c->pinon = !gx2_rtordnopin;
	const int x10un = s_x10.on && !gx2_x10_armed_eff(&s_x10, we_marshal());
	float ru[4] = { 1e9f, -1e9f, 1e9f, -1e9f };
	const int phon = rtord_ph_on;
#define PT() (phon ? wiiu_tb_now() : 0ull)
	const unsigned long long tl0 = PT();
	int sc_k[4] = { 1 << 30, 0, 0, 0 }, sc_v[4] = { 0, 0, 0, 0 };
	unsigned long long pm = 0, pu = 0, pf = 0;
	int rs_ok = 0, rs_unk = 0, rs_nr = 0, rs_r[2][4];
	for (int o = 0; o < n; o++) {
		const unsigned long long q0 = PT();
		const GX2Op *op = &rep_ops[o];
		rtord_in_t *const in = &c->in[o];
		__asm__ volatile("dcbz 0,%0" : : "r"(in) : "memory");
		__asm__ volatile("dcbz 0,%0" : : "r"((char *)in + 32) : "memory");
		if (op->kind != 0) { in->bar = RB_KIND; pm += PT() - q0; continue; }
		const unsigned long long m1 = PT();
		pm += m1 - q0;
		if (op->tex != NULL && (o == 0 || !rtord_merge_ok(&rep_ops[o - 1], op))) {
			rs_ok = 0;
			ru[0] = ru[2] = 1e9f; ru[1] = ru[3] = -1e9f;
			for (int e = o; e < n && (e == o || rtord_merge_ok(&rep_ops[e - 1], &rep_ops[e])); e++) {
				const float *b = o_uvb[e];
				if (b[0] >= 1e9f) continue;
				if (b[0] < ru[0]) ru[0] = b[0];
				if (b[1] > ru[1]) ru[1] = b[1];
				if (b[2] < ru[2]) ru[2] = b[2];
				if (b[3] > ru[3]) ru[3] = b[3];
			}
		}
		const unsigned long long m2 = PT();
		pu += m2 - m1;
		const int vend = (o + 1 < n) ? rep_ops[o + 1].v0 : rep_nv;
		const int vcap = vend < GX2_MAX_VERTS ? vend : GX2_MAX_VERTS;
		const int mck = (op->mflags & 5) != 0;
		in->dstb = op->blend != 0;
		in->rdw = in->dstb || mck;
		int bar = 0;
		if (op->icount > 0 && op->iofs >= 0) {
			if (op->iofs + op->icount > rep_ni || vend <= op->v0) bar = RB_XOWN;
			else {
				int lo = 1 << 30, hi = -1;
				rtord_idxrange(rep_idx + op->iofs, op->icount, &lo, &hi);
				if (lo < op->v0 || hi >= vend) bar = RB_XOWN;
			}
		}
		const unsigned long long m3 = PT();
		pf += m3 - m2;
		if (!bar && vend > vcap) bar = RB_PART;
		int cx, cy, sw, sh;
		if (op->dx == sc_k[0] && op->dy == sc_k[1] && op->cw == sc_k[2] && op->ch == sc_k[3]) { cx = sc_v[0]; cy = sc_v[1]; sw = sc_v[2]; sh = sc_v[3]; }
		else {
			cx = op->dx; cy = op->dy; sw = op->cw; sh = op->ch;
			sc_k[0] = cx; sc_k[1] = cy; sc_k[2] = sw; sc_k[3] = sh;
			if (cx < 0) { sw += cx; cx = 0; }
			if (cy < 0) { sh += cy; cy = 0; }
			if (cx + sw > VRAM_W) sw = VRAM_W - cx;
			if (cy + sh > VRAM_H) sh = VRAM_H - cy;
			sc_v[0] = cx; sc_v[1] = cy; sc_v[2] = sw; sc_v[3] = sh;
		}
		if (bar == RB_XOWN || bar == RB_PART) { in->unkfp = 1; in->bar = (uint8_t)bar; pa += PT() - m3; continue; }
		in->bbok = 1;
		const unsigned long long q1 = PT();
		pa += q1 - m3;
		unsigned long long q2 = q1, q3 = q1;
		if (sw > 0 && sh > 0 && vcap > op->v0) {
			float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
			const unsigned long long qv = PT();
			for (int v = op->v0; v < vcap; v++) {
				const float vx = rep_xy[v * 2], vy = rep_xy[v * 2 + 1];
				bx0 = rtord_fmin(bx0, vx); bx1 = rtord_fmax(bx1, vx);
				by0 = rtord_fmin(by0, vy); by1 = rtord_fmax(by1, vy);
			}
			q2 = PT(); pb += q2 - qv;
			if (rtord_wrect(in, bx0, by0, bx1, by1, cx, cy, sw, sh)) rto_st.nwnear++;
		}
		q3 = PT(); if (q3 > q2) pc += q3 - q2;
		if (!in->hasw) in->rdw = 0;
		int unk = 0;
		if (op->tex != NULL) {
			if (!rs_ok) {
				rs_unk = 0; rs_nr = 0;
				if (ru[0] >= 1e9f) rs_unk = 1;
				else {
					const uint32_t woff = op->page_off >> 1;
					const int px = (int)(woff & 1023), py = (int)(woff >> 10);
					const int rsh = (op->bpp == 0) ? 2 : (op->bpp == 1) ? 1 : 0;
					int t[4] = { px + (rtord_flr(ru[0] * 256.0f) >> rsh), py + rtord_flr(ru[2] * 256.0f),
						     px + (rtord_flr(ru[1] * 256.0f) >> rsh) + 1, py + rtord_flr(ru[3] * 256.0f) + 1 };
					if (t[0] < 0 || t[1] < 0 || t[2] > VRAM_W || t[3] > VRAM_H) rs_unk = 1;
					else {
						if (op->mflags & (2 | 512)) rtord_pad(t, 8);
						memcpy(rs_r[0], t, sizeof t); rs_nr = 1;
					}
					if (op->bpp != 2) {
						const int clx = op->clutP & 1023, cly = op->clutP >> 10, cwd = (op->bpp == 1) ? 256 : 16;
						if (clx + cwd > VRAM_W || cly >= VRAM_H) rs_unk = 1;
						else {
							int q[4] = { clx, cly, clx + cwd, cly + 1 };
							memcpy(rs_r[rs_nr], q, sizeof q); rs_nr++;
						}
					}
				}
				rs_ok = 1;
			}
			if (o_uvb[o][0] >= 1e9f || rs_unk) unk = 1;
			else if (rs_nr) { memcpy(in->r, rs_r, sizeof rs_r); in->nr = (uint8_t)rs_nr; }
		}
		if (unk) in->nr = 0;
		if (op->mflags & 1024) bar = RB_RECT;
		else if (x10un && mck) bar = RB_X10;
		else if (unk) bar = RB_UNK;
		in->bar = (uint8_t)bar;
		pd += PT() - q3;
	}
#undef PT
	const unsigned long long tl1 = wiiu_tb_now();
	rtord_run(c);
	const unsigned long long t1 = wiiu_tb_now();
	rto_st.applied++; rto_st.ops += (unsigned)n; rto_st.windows += (unsigned)c->nwin; rto_st.moved += (unsigned)c->moved;
	rto_st.levels += (unsigned)c->levels; if ((unsigned)c->maxl > rto_st.levels_max) rto_st.levels_max = (unsigned)c->maxl;
	for (int i = 0; i < RB_N; i++) rto_st.bar[i] += c->nbar[i];
	{ unsigned long long *ph = rto_st.ph[core]; ph[0] += tl0 - t0; ph[1] += pa + pm + pu + pf; ph[11] += pm; ph[12] += pu; ph[13] += pf; ph[2] += pb; ph[3] += pc; ph[4] += pd; ph[5] += c->tk[0]; ph[6] += c->tk[1]; ph[7] += c->tk[2]; ph[8] += c->tk[3]; ph[9] += tl1 - tl0; ph[10] += t1 - tl1; }
	rto_st.ticks_pre[core] += t1 - t0; rto_st.ticks_diag[core] += wiiu_tb_now() - t1; rto_st.napp[core]++;
	rto_last_app = 1;
	{ rtg_pend = RTG_APPLY; rtg_snap = rts_n_dstb; rtg_snap_all = rts_n; rtg_t0 = wiiu_tb_now(); }
	rtord_fl_n[0] = rtord_fl_n[1] = rtord_fl_n[2] = 0;
	return c;
}
static void rtord_print(void)
{
	if (gx2_rtord < 0) return;
	rtord_sync_acct();
	rto_last_app = 0; rto_snap_e = rto_snap_s = 0;
	const unsigned a = rto_st.applied ? rto_st.applied : 1, sn = rto_st.shn ? rto_st.shn : 1;
	unsigned long long up[3], ud[3];
	for (int i = 0; i < 3; i++) { const unsigned k = rto_st.napp[i] ? rto_st.napp[i] : 1; up[i] = wiiu_tb_us(rto_st.ticks_pre[i] / k); ud[i] = wiiu_tb_us(rto_st.ticks_diag[i] / k); }
	SysPrintf("[rtord] chk fbq_unpin=%u (must be 0) xown=%u pin=%u runs=%u viol=%u flushviol=%u inj=%u/%u injf=%u skipinj=%u sets=%u applied=%u off_diag=%u split_g=%u | flcov chkrep=%u dfr=%u rec=%u vc=%u vcn=%u nopoke=%d fbquad=%d\n",
		  rto_st.fbq_unpin, rto_st.bar[RB_XOWN], rto_st.bar[RB_PIN], rto_st.chk_n, rto_st.chk_viol, rto_st.flush_viol, rto_st.inj_done, rto_st.inj_none,
		  rto_st.injf_done, rts_injskipped, rto_st.sets, rto_st.applied, rto_st.off_diag, rto_st.split_g,
		  rto_st.fl_chkrep, rto_st.fl_dfr, rto_st.fl_rec, rto_st.fl_vc, rto_st.fl_vcn, gx2_nopoke, gx2_fbquad);
	SysPrintf("[rtord] shape per applied replay: ops=%u windows=%.1f moved=%u levels=%.1f syncs_emitted=%.1f elided=%.1f shadow_in=%.1f shadow_new=%.1f (%u sampled) max_lvl=%u | barriers kind=%u rect=%u unk=%u part=%u x10=%u cap=%u sci=%u tw=%u nwnear=%u | us_pre c0=%llu(n=%u) c1=%llu(n=%u) c2=%llu(n=%u) us_diag c0=%llu c1=%llu c2=%llu\n",
		  rto_st.ops / a, (double)rto_st.windows / a, rto_st.moved / a, (double)rto_st.levels / a,
		  (double)rto_st.sync_e / a, (double)rto_st.sync_s / a, (double)rto_st.sh_in / sn, (double)rto_st.sh_new / sn, rto_st.shn, rto_st.levels_max,
		  rto_st.bar[RB_KIND], rto_st.bar[RB_RECT], rto_st.bar[RB_UNK], rto_st.bar[RB_PART], rto_st.bar[RB_X10], rto_st.bar[RB_CAP],
		  rto_st.bar[RB_SCI], rto_st.bar[RB_TW], rto_st.nwnear,
		  up[0], rto_st.napp[0], up[1], rto_st.napp[1], up[2], rto_st.napp[2], ud[0], ud[1], ud[2]);
	{
		static const char *const pn[14] = { "preloop", "opsetup", "vbbox", "wrect_pr", "readset", "run_tex", "run_lvl", "run_upd", "run_sort", "loop", "afterrun", "os_ms", "os_uvu", "os_f3" };
		for (int k = 0; k < 3 && rtord_ph_on; k++) {
			if (!rto_st.napp[k]) continue;
			char b[480]; int l = 0;
			for (int i = 0; i < 14; i++) l += snprintf(b + l, sizeof b - (size_t)l, " %s=%llu", pn[i], (unsigned long long)wiiu_tb_us(rto_st.ph[k][i] / rto_st.napp[k]));
			SysPrintf("[rtord] phases c%d (us per replay, n=%u):%s | ops_in=%u loop_drawn=%u (per applied replay x1000, all cores)\n", k, rto_st.napp[k], b,
				  (unsigned)(rto_st.ops * 1000ull / a), (unsigned)(rto_st.drawn * 1000ull / a));
		}
	}
	memset(&rto_st, 0, sizeof rto_st);
	rts_injskipped = 0;
}
static inline void rtord_fl(int buf, int *i0, int *i1, int v0, int vhi)
{
	if (*i0 < 0 || v0 < *i0) *i0 = v0;
	if (vhi > *i1) *i1 = vhi;
	if (rtord_chkf) { rto_st.fl_rec++; const int k = rtord_fl_n[buf]; if (k < RTORD_MAXOPS) { rtord_fl_r[buf][k][0] = v0; rtord_fl_r[buf][k][1] = vhi; rtord_fl_n[buf] = k + 1; } }
}
static inline void rtord_fl_verify(int buf, int i0, int i1)
{
	if (!rtord_chkf) return;
	rto_st.fl_vc++; if (rtord_fl_n[buf] > 0) rto_st.fl_vcn++;
	if (rtord_injf_arm && rtord_fl_n[buf] > 0) { i0 = rtord_fl_r[buf][0][0] + 1; rtord_injf_arm = 0; rto_st.injf_done++; }
	for (int k = 0; k < rtord_fl_n[buf]; k++)
		if (i0 < 0 || rtord_fl_r[buf][k][0] < i0 || rtord_fl_r[buf][k][1] > i1) rto_st.flush_viol++;
	rtord_fl_n[buf] = 0;
}
static void rtord_book(const GX2Op *op, const int16_t *pr)
{
	const int pb0 = pr[0], qc0 = pr[1], pb1 = pr[2], qc1 = pr[3];
	if (op->tex == NULL && !(op->mflags & 1))
		bmp_andn(fb_stpmap, VRAM_W / 32, pb0, qc0, pb1, qc1);
	mf_dirty(pb0, qc0, pb1, qc1);
	fb_unsynced_set(pb0, qc0, pb1, qc1);
	if (fb_x0 < 0) { fb_x0 = pb0; fb_y0 = qc0; fb_x1 = pb1; fb_y1 = qc1; }
	else {
		if (pb0 < fb_x0) fb_x0 = pb0;
		if (qc0 < fb_y0) fb_y0 = qc0;
		if (pb1 > fb_x1) fb_x1 = pb1;
		if (qc1 > fb_y1) fb_y1 = qc1;
	}
}
static void replay_body(int src_x, int src_y, int w, int h)
{
	GT_GUARD();
	v1s_shadow_t *const me = &v1s_sh[OSGetCoreId() % 3];
	int ops_bound = 0;
	s_ps_cur = NULL;
	unsigned long long rp_t0 = wiiu_tb_now();
	unsigned v1p_mark_n = 0; uint64_t v1p_mark_tk = 0, v1p_choose_tk = 0;
	unsigned v1p_choose_n = 0;

	if (!o_vs)
		return;
	o_replayed = 1;
	o_dump_armed = -1;
	if (we_marshal()) { if (sw_gpu > 0) { int half = (int)sw_stg.height / 2; sw_stg_row = (gx2w_job.sel & 1) * half; sw_wk_hi[gx2w_job.sel & 1] = 0; } stgt_tick(); }

	if (wf_mkbase >= 0) {
		unsigned need = wf_mkneed_cur + (o_mk_v > wf_mkbase ? (unsigned)(o_mk_v - wf_mkbase) : 0);
		if (need > wf_mkneed_max) wf_mkneed_max = need;
	}
	wf_mkneed_cur = 0; wf_mkbase = rep_nv;
	o_mk_set = rep_sel;
	o_mk_v = rep_nv; o_mk_i = rep_ni;
	o_mk_blits = 0;
	mk_i0 = -1;
	memset(o_slim_v, 0, sizeof o_slim_v);

	if (gx2_yswap > 0) {
		int drb = 0;
		for (int o = 0; o < rep_nops; o++) {
			if (rep_ops[o].kind == 1) { drb = rep_ops[o].by; break; }
			if (rep_ops[o].kind == 0) {
				drb = rep_ops[o].dy >= 240 ? 240 : 0;
				break;
			}
		}
		o_vyshift = (drb < 240) ? 240 : -240;
	} else
		o_vyshift = 0;
	bfbp_frame(src_x, src_y, w, h);
	o_ndraws = 0;
	if (gx2_vtag > 0) { static unsigned vtag_ctr;
		unsigned t = ++vtag_ctr;
		rep_xy[GX2_MAX_VERTS * 2 - 1] = (float)t;
		rep_xy[GX2_MAX_VERTS * 2 - 2] = (float)(t ^ 0x5a5a5a5a);
		rep_uv[GX2_MAX_VERTS * 2 - 1] = (float)t;
		rep_uv[GX2_MAX_VERTS * 2 - 2] = (float)(t ^ 0x5a5a5a5a);
		((uint32_t *)rep_col)[GX2_MAX_VERTS - 1] = t;
		PRMB(o_prm, 50)[GX2_MAX_VERTS * 50 - 1] = (float)t;
		PRMB(o_prm2, 50)[GX2_MAX_VERTS * 50 - 1] = (float)t;
		attr_flush_inv_xk(
			PRMB(o_prm, 50), GX2_MAX_VERTS, 200);
		attr_flush_inv_xk(
			PRMB(o_prm2, 50), GX2_MAX_VERTS, 200);
	}

	long long inv_nv = (gx2_vtag > 0) ? (long long)GX2_MAX_VERTS : (long long)rep_nv;
	attr_flush_inv_xk(
		rep_xy, inv_nv, 8);
	attr_flush_inv_xk(
		rep_uv, inv_nv, 8);
	attr_flush_inv_xk(
		rep_col, inv_nv, 4);
	attr_flush_inv_xk(
		rep_idx, rep_ni, 2);

#define GX2_IDX_SLOTS 64
	static uint16_t o_idx_stage[GX2_MAX_IDX * GX2_IDX_SLOTS];
	static unsigned o_idx_rot;
	unsigned o_idx_off = (o_idx_rot++ % GX2_IDX_SLOTS) * GX2_MAX_IDX;
	memcpy(o_idx_stage + o_idx_off, rep_idx, rep_ni * 2);
	attr_flush_inv_xk(
		o_idx_stage + o_idx_off, rep_ni, 2);
	const uint16_t *draw_idx = o_idx_stage + o_idx_off;

	if (rep_msk_len > 0) {
		GX2Surface *msf = &g_vram[rep_sel].surface;
		int wrow = (rep_msk_len + 15) >> 4;
		int rows = (wrow + 1023) >> 10;
		uint8_t *d = (uint8_t *)msf->image +
			VRAM_H * msf->pitch * 2;
		for (int r = 0; r < rows; r++) {
			const uint16_t *mw = rep_msk + r * 1024;
			uint8_t *dr = d + r * msf->pitch * 2;
			for (int i = 0; i < 1024; i++) {
				dr[i * 2]     = (uint8_t)mw[i];
				dr[i * 2 + 1] = (uint8_t)(mw[i] >> 8);
			}
		}
		tex_inv_rows(msf->image, msf->imageSize, msf->pitch * 2,
			VRAM_H, VRAM_H + rows);
		g_vram_touch(msf);
	}

	GX2SetColorBuffer(&o_fb, GX2_RENDER_TARGET_0);
	GX2SetColorBuffer(OP_RT1(), GX2_RENDER_TARGET_1);
	if (s_x10.on) {
		if (gx2_nocmk < 0) gx2_nocmk = 0;
		extern unsigned int frame_counter; const int mk = we_marshal(); if (!gx2_x10_armed_eff(&s_x10, mk)) { const int first = gx2_x10_scan(rep_ops, rep_nops, gx2_nocmk > 0); if (gx2_x10_stream(&s_x10, gx2_mskp, mk, first))
				SysPrintf("[x10] armed at stream %u frame %u op %d\n", s_x10.streams, (unsigned)frame_counter, first);
		}
	}
	mskp_rt(1);
	if (gx2_mskp > 0) {
		gx2_mgen = gx2_mgen % 127u + 1u;
		mgen_bits = 0;
	} else
		mgen_bits = 0;
	GX2SetViewport(0.0f, 0.0f, VRAM_W * gx2_hires, VRAM_H * gx2_vres, 0.0f, 1.0f);
	if (!o_fb_seeded) {
		marker_sync_rect(0, 0, VRAM_W, VRAM_H, 1, NULL, 0, NULL);
		{ memcpy(vram_sync, rep_vram, sizeof(vram_sync));
			memset(po_bits, 0, sizeof(po_bits)); gx2_vwr_reset(rep_vram);
		} o_fb_seeded = 1;
	} else if (o_fb_need_sync) {
		marker_sync_rect(0, 0, VRAM_W, VRAM_H, 0, NULL, 0, NULL);
		o_fb_need_sync = 0;
	}
	po_x0 = VRAM_W; po_y0 = VRAM_H; po_x1 = 0; po_y1 = 0;
	for (int o = 0; o < rep_nops; o++) {
		const GX2Op *m = &rep_ops[o]; if (m->kind != 1 || m->bw <= 0 || m->bh <= 0) continue;
		if (m->bx < po_x0) po_x0 = m->bx;
		if (m->by < po_y0) po_y0 = m->by;
		if (m->bx + m->bw > po_x1) po_x1 = m->bx + m->bw;
		if (m->by + m->bh > po_y1) po_y1 = m->by + m->bh;
	}

	fb_x0 = -1;
	if (gx2_rtsync_reset) rts_hook(RTH_RESET);
	memset(fb_unsynced, 0, sizeof(fb_unsynced));
	fbq_fired = fbq_skipped = 0;
	fbq_us = 0;

	memset(fb_sampmap, 0, sizeof(fb_sampmap));
	const int drt_on = gx2_drtight_on() && dr_sync_pending &&
			   s_ph[pend_buf] == DRT_PH_T;
	dr_tight_fresh = drt_on;
	if (drt_on) { dr_tight_valid = 1; s_dt_tbuilds++; }
	const int drt_shrink = gx2_drshrink_on();
	const int aud_on = gx2_drsaud_on() && dr_sync_pending;
	s_aud_fresh = aud_on;
	if (aud_on) memset(s_aud_map, 0, sizeof s_aud_map);
	unsigned long long drt_b0 = 0, drt_acc = 0;
	if (drt_on) {
		drt_b0 = wiiu_tb_now();
		memset(dr_tight, 0, sizeof(dr_tight));
		drt_acc = wiiu_tb_now() - drt_b0;
	}
	if (gx2_novovr > 0 && o_vovr.surface.image) {
		GX2Surface *vs = &o_vovr.surface;
		uint32_t vsz = vs->pitch * 4 * vs->height;
		if (gx2_awr > 0) awr_note(__LINE__, AWR_W, 6, 0);
		memset(vs->image, 0, vsz);
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, vs->image, vsz);
		memset(fb_ovrmark, 0, sizeof(fb_ovrmark));
		rts_hook(RTH_NOVOVR);
	}
	int pmx0 = -1, pmy0 = -1, pmx1 = -1, pmy1 = -1;
	for (int o = 0; o < rep_nops; o++) {
		const GX2Op *sop = &rep_ops[o];
		if (sop->kind != 0) continue;
		if ((sop->mflags & 5) == 1) {
			int mx0 = sop->dx < 0 ? 0 : sop->dx;
			int my0 = sop->dy < 0 ? 0 : sop->dy;
			int mx1 = sop->dx + sop->cw > VRAM_W ? VRAM_W
						: sop->dx + sop->cw;
			int my1 = sop->dy + sop->ch > VRAM_H ? VRAM_H
						: sop->dy + sop->ch;
			if (mx0 == pmx0 && my0 == pmy0 &&
			    mx1 == pmx1 && my1 == pmy1)
				continue;
			pmx0 = mx0; pmy0 = my0; pmx1 = mx1; pmy1 = my1;
			bmp_or(fb_sampmap, (VRAM_W / 4) / 32,
			       mx0 >> 2, my0 >> 2,
			       ((mx1 - 1) >> 2) + 1, ((my1 - 1) >> 2) + 1);
			if (drt_on) {
				drt_b0 = wiiu_tb_now();
				drt_rect_px(dr_tight, (VRAM_W / 4) / 32,
					    VRAM_W, VRAM_H, mx0, my0, mx1, my1);
				drt_acc += wiiu_tb_now() - drt_b0;
			}
			if (aud_on)
				drt_rect_px(s_aud_map, (VRAM_W / 4) / 32,
					    VRAM_W, VRAM_H, mx0, my0, mx1, my1);
		}
	}
	const int drt_fbq = drt_on && gx2_fbquad > 0 && gx2_nofb <= 0 &&
			    !gx2_nodrfbq_on();
	const int aud_fbq = aud_on && gx2_fbquad > 0 && gx2_nofb <= 0;
	int ux0 = VRAM_W, uy0 = VRAM_H, ux1 = 0, uy1 = 0;
	for (int o = 0; o < rep_nops; o++) {
		const GX2Op *sop = &rep_ops[o];
		float *b = o_uvb[o];
		const int sux0 = ux0, suy0 = uy0, sux1 = ux1, suy1 = uy1;
		if (sop->kind == 0) {
			int ax0 = sop->dx < 0 ? 0 : sop->dx;
			int ay0 = sop->dy < 0 ? 0 : sop->dy;
			int ax1 = sop->dx + sop->cw > VRAM_W ? VRAM_W : sop->dx + sop->cw;
			int ay1 = sop->dy + sop->ch > VRAM_H ? VRAM_H : sop->dy + sop->ch;
			if (ax1 > ax0 && ay1 > ay0) {
				if (ax0 < ux0) ux0 = ax0;
				if (ay0 < uy0) uy0 = ay0;
				if (ax1 > ux1) ux1 = ax1;
				if (ay1 > uy1) uy1 = ay1;
			}
		}
		b[0] = 1e9f;
		if (sop->kind != 0 || sop->tex == NULL)
			continue;
		int sv1 = (o + 1 < rep_nops) ? rep_ops[o + 1].v0 : rep_nv;
		float u0 = 1e9f, u1 = -1e9f, v0f = 1e9f, v1f = -1e9f;
		for (int v = sop->v0; v < sv1 && v < GX2_MAX_VERTS; v++) {
			float uu = rep_uv[v * 2], vv = rep_uv[v * 2 + 1];
			if (uu < u0) u0 = uu;
			if (uu > u1) u1 = uu;
			if (vv < v0f) v0f = vv;
			if (vv > v1f) v1f = vv;
		}
		if (sv1 <= sop->v0)
			continue;
		if (sop->tw & 1u) {
			const int tx0 = (int)((sop->tw >> 7) & 31u) << 3, ty0 = (int)((sop->tw >> 12) & 31u) << 3;
			const int tww = 8 << ((sop->tw >> 1) & 7u), twh = 8 << ((sop->tw >> 4) & 7u);
			u0 = (float)tx0 / 256.0f; u1 = (float)(tx0 + tww - 1) / 256.0f;
			v0f = (float)ty0 / 256.0f; v1f = (float)(ty0 + twh - 1) / 256.0f;
		}
		b[0] = u0; b[1] = u1; b[2] = v0f; b[3] = v1f;
		uint32_t sw = sop->page_off >> 1;
		int sh = (sop->bpp == 0) ? 2 : (sop->bpp == 1) ? 1 : 0;
		int rx0 = (sw & 1023) + ((int)floorf(u0 * 256.0f) >> sh);
		int rx1 = (sw & 1023) + ((int)floorf(u1 * 256.0f) >> sh) + 1;
		int ry0 = (sw >> 10) + (int)floorf(v0f * 256.0f);
		int ry1 = (sw >> 10) + (int)floorf(v1f * 256.0f) + 1;
		if (drt_on) {
			drt_b0 = wiiu_tb_now();
			drt_mark_op(dr_tight, (VRAM_W / 4) / 32, VRAM_W, VRAM_H,
				    rx0, ry0, rx1, ry1, sop->bpp, sop->clutP,
				    drt_shrink);
			drt_acc += wiiu_tb_now() - drt_b0;
		}
		if (aud_on)
			drt_mark_op(s_aud_map, (VRAM_W / 4) / 32, VRAM_W, VRAM_H,
				    rx0, ry0, rx1, ry1, sop->bpp, sop->clutP, 0);
		int tsx0 = rx0 < 0 ? 0 : rx0, tsy0 = ry0 < 0 ? 0 : ry0;
		int tsx1 = rx1 > VRAM_W ? VRAM_W : rx1, tsy1 = ry1 > VRAM_H ? VRAM_H : ry1;
		if (sop->bpp != 2) {
			int clx = sop->clutP & 1023, cly = sop->clutP >> 10;
			int cw = (sop->bpp == 1) ? 256 : 16;
			if (clx < rx0) rx0 = clx;
			if (clx + cw > rx1) rx1 = clx + cw;
			if (cly < ry0) ry0 = cly;
			if (cly + 1 > ry1) ry1 = cly + 1;
		}
		if (rx0 < 0) rx0 = 0; if (ry0 < 0) ry0 = 0;
		if (rx1 > VRAM_W) rx1 = VRAM_W;
		if (ry1 > VRAM_H) ry1 = VRAM_H;
		if (rx1 <= rx0 || ry1 <= ry0)
			continue;
		if ((drt_fbq || aud_fbq) && sop->bpp != 2 && sux1 > sux0 && suy1 > suy0) {
			int clx = sop->clutP & 1023, cly = sop->clutP >> 10;
			int cw = (sop->bpp == 1) ? 256 : 16;
			int cx1 = clx + cw > VRAM_W ? VRAM_W : clx + cw;
			int tex_in = tsx0 < sux1 && tsx1 > sux0 &&
				     tsy0 < suy1 && tsy1 > suy0;
			int clut_in = clx < sux1 && cx1 > sux0 &&
				      cly < suy1 && cly + 1 > suy0;
			if (tex_in && clut_in) {
				int mx0 = rx0 > sux0 ? rx0 : sux0;
				int my0 = ry0 > suy0 ? ry0 : suy0;
				int mx1 = rx1 < sux1 ? rx1 : sux1;
				int my1 = ry1 < suy1 ? ry1 : suy1;
				if (drt_fbq) {
					drt_b0 = wiiu_tb_now();
					drt_rect_px(dr_tight, (VRAM_W / 4) / 32,
						    VRAM_W, VRAM_H, mx0, my0, mx1, my1);
					drt_acc += wiiu_tb_now() - drt_b0;
				}
				if (aud_fbq)
					drt_rect_px(s_aud_map, (VRAM_W / 4) / 32,
						    VRAM_W, VRAM_H, mx0, my0, mx1, my1);
			}
		}
		bmp_or(fb_sampmap, (VRAM_W / 4) / 32,
		       rx0 >> 2, ry0 >> 2,
		       ((rx1 - 1) >> 2) + 1, ((ry1 - 1) >> 2) + 1);
	}
	s_dt_build_tb += drt_acc; if (dr_sync_pending) gx2_dr_sync();
	dr_tight_fresh = 0;
	s_aud_fresh = 0;
	int pfx0 = -1, pfy0 = -1, pfx1 = -1, pfy1 = -1;
	for (int o = 0; o < rep_nops; o++) {
		const GX2Op *sop = &rep_ops[o];
		if (sop->kind != 0 || sop->cw <= 0 || sop->ch <= 0) continue;
		int mx0 = sop->dx < 0 ? 0 : sop->dx;
		int my0 = sop->dy < 0 ? 0 : sop->dy;
		int mx1 = sop->dx + sop->cw > VRAM_W ? VRAM_W
		                                     : sop->dx + sop->cw;
		int my1 = sop->dy + sop->ch > VRAM_H ? VRAM_H
		                                     : sop->dy + sop->ch;
		if (mx0 == pfx0 && my0 == pfy0 && mx1 == pfx1 && my1 == pfy1)
			continue;
		pfx0 = mx0; pfy0 = my0; pfx1 = mx1; pfy1 = my1;
		bmp_or(fb_ovrmark, (VRAM_W / 4) / 32,
		       mx0 >> 2, my0 >> 2,
		       ((mx1 - 1) >> 2) + 1, ((my1 - 1) >> 2) + 1);
	}
	if (gx2_preval > 0) {
		for (int o = 0; o < rep_nops; o++) {
			const GX2Op *op = &rep_ops[o];
			if (op->kind != 0) continue;
			int vend = (o + 1 < rep_nops) ? rep_ops[o + 1].v0
			                            : rep_nv;
			uint32_t woff = op->page_off >> 1;
			uint32_t mode = (op->tex == NULL) ? 0u :
				(op->bpp == 2 ? 1u : op->bpp == 1u ? 2u : 3u);
			if (op->mflags & 4) mode += 16u;
			else if (op->mflags & 1) mode += 4u;
			if (op->mflags & 2) mode += 8u;
			int dstfb_op = rep_bfb && op->blend != 0;
			uint32_t blcode = (op->tex != NULL || dstfb_op) ?
				(uint32_t)op->blend : 0u;
			if (dstfb_op) mode += 32u;
			int two = (op->tex != NULL && op->blend == 3 && !dstfb_op);
			for (int v = op->v0; v < vend && v < GX2_MAX_VERTS; v++) {
				float *p = PRMB(o_prm, 50) + v * 50;
				p[0] = 2.0f / VRAM_W; p[1] = -2.0f / VRAM_H;
				p[2] = -1.0f;
				p[3] = 1.0f - (float)o_vyshift * (2.0f / VRAM_H);
				if (bias_on()) {
					p[2] += (-0.5f + GX2_EDGE_EPS) * p[0];
					p[3] += ( 0.5f - GX2_EDGE_EPS) * p[1];
				}
				p[4] = (float)((woff & 1023) | GX2_TW_PMX(op->tw));
				p[5] = (float)((woff >> 10) | GX2_TW_PMY(op->tw));
				p[6] = (float)(op->clutP & 1023);
				p[7] = (float)(op->clutP >> 10);
				p[8] = (float)mode;
				p[9] = (float)(blcode |
					((op->mflags & 8) << 1) |
					((op->mflags & 16) << 1) |
					((op->mflags & 32) << 3) |
					((op->mflags & 64) << 4) |
					((op->mflags & 128) << 4) |
					((op->mflags & 256) << 1) |
					((op->mflags & 512) << 5) |
					gx2_scale_bits() | texgrid_bits() | mgen_bits);
				if (op->mflags & 2)
					memcpy(p + 10, rep_qd + v * 32, 128);
				else if (op->mflags & (4 | 512))
					memcpy(p + 10, rep_qd + v * 32, 32);
				if (op->mflags & 128)
					memcpy(p + 42, rep_qs + v * 8, 32);
				if (two) {
					float *q = PRMB(o_prm2, 50) + v * 50;
					memcpy(q, p, 200);
					q[9] = (float)(5u | ((op->mflags & 8) << 1) |
					((op->mflags & 16) << 1) |
					((op->mflags & 32) << 3) |
					((op->mflags & 64) << 4) |
					((op->mflags & 128) << 4) |
					((op->mflags & 256) << 1) |
					((op->mflags & 512) << 5) |
					gx2_scale_bits() | texgrid_bits() | mgen_bits);
				}
			}
			{
			  static const int s_nouvf = 0;
			  if (gx2_hshift && !s_nouvf && op->tex != NULL &&
			      !(op->mflags & (2 | 512)))
				uvdir_flags(op, PRMB(o_prm, 50), 50, vend); }
		}
		attr_flush_inv_xk(
			PRMB(o_prm, 50), (o_mk_v < GX2_MAX_VERTS ? o_mk_v : GX2_MAX_VERTS), 200);
		attr_flush_inv_xk(
			PRMB(o_prm2, 50), (o_mk_v < GX2_MAX_VERTS ? o_mk_v : GX2_MAX_VERTS), 200);
	}
	int defer_prm_inv = gx2_nodfrinv ?
		(!o_pr_armed && gx2_nopoke > 0 && gx2_fbquad > 0) :
		(we_marshal() && o_pr_armed <= 0 && gx2_nopoke > 0 && gx2_fbquad > 0);
	dfr_n_all++; if (defer_prm_inv) {
		dfr_n_rep++; if (!gx2_nodfrinv) {
			dfr_job_had = 1; for (int b = 0; b < 3; b++) {
				float *hp; unsigned hk, hkb; uint32_t hs; dfr_buf(b, 0, rep_nv, &hp, &hk, &hkb);
				if (attrinv_size((long long)rep_nv, hk, &hs) && hp) GX2Invalidate(GX2_INVALIDATE_MODE_ATTRIBUTE_BUFFER, (void *)hp, hs);
			}
		}
	}
	s_mk_defer = (!o_pr_armed && gx2_nopoke > 0 && gx2_fbquad > 0) && gx2_mkbatch > 0;
	int slim_i0 = -1, slim_i1 = 0, prm_i0 = -1, prm_i1 = 0, prm2_i0 = -1, prm2_i1 = 0;
	sw_dfr[0] = &slim_i0; sw_dfr[1] = &slim_i1; sw_dfr[2] = &prm_i0; sw_dfr[3] = &prm_i1; sw_dfr[4] = &prm2_i0; sw_dfr[5] = &prm2_i1;
	sw_reset(); sw_gpu_pend = 0; cq_n = 0; cq_pts = 0; if (we_marshal()) bfb_job_seen = 0;
	wf_rep++; { static unsigned rtf; if (++rtf % 600 == 0) {
		SysPrintf("[dfr] replays=%u deferred=%u mid_flushes=%u ranges=%u kb=%llu core1_drains=%u nodfrinv=%d (per 600 replays)\n", dfr_n_all, dfr_n_rep, dfr_n_mid, dfr_n_ranges, dfr_bytes >> 10, dfr_n_drain, gx2_nodfrinv);
		dfr_n_all = dfr_n_rep = dfr_n_mid = dfr_n_ranges = dfr_n_drain = 0; dfr_bytes = 0; if (gx2_rtord > 0) rtgate_print();
		rtord_print();
		SysPrintf("[rtsync] n=%u skip=%u dstb_sync=%u dstb_skip=%u rtread_sync=%u gd_sync=%u all=%u (per 600 replays)\n",
			rts_n, rts_skip, rts_n_dstb, rts_n_dstb_skip, rts_n_rd, rts_n_gd,
			rts_n - rts_n_dstb - rts_n_rd);
		SysPrintf("[rtsync] dstb_why nw=%u unk=%u hit=%u gd=%u nw_skip=%u (per 600 replays; dstb_sync=%u)\n",
			rts_why_nw, rts_why_unk, rts_why_hit, rts_why_gd, rts_why_nwskip, rts_n_dstb);
		if (gx2_rts1 > 0) {
			SysPrintf("[rts1] dstb decisions %u: exact-skip %u exact-hit %u bitmap-fallback %u (invalid: ovf %u vcap %u nonrect %u)\n", rts1_ns + rts1_nh + rts1_nf, rts1_ns, rts1_nh, rts1_nf, rts1_nfw[RTS1_OVF], rts1_nfw[RTS1_VCAP], rts1_nfw[RTS1_NONRECT]);
			rts1_ns = rts1_nh = rts1_nf = 0; memset(rts1_nfw, 0, sizeof rts1_nfw); rts1_chkn = rts1_chkdis = rts1_chkviol = rts1_chkskip = 0;
		}
		rts_why_nw = rts_why_unk = rts_why_hit = rts_why_gd = rts_why_nwskip = 0;
		SysPrintf("[rtsync] hooks");
		for (int i = 0; i < RTH_N; i++) SysPrintf(" %s=%u", rts_hook_name[i], rts_hook_n[i]);
		SysPrintf(" gd_ev_other=%u gd_ev_mf_flush=%u\n", rts_gd_ev, rts_gd_ev_mf);
		{
			char wb[480]; int k = snprintf(wb, sizeof wb, "[wfail]");
			for (int i = 0; i < WF_N; i++)
				k += snprintf(wb + k, sizeof wb - k, " site_%s=%u", wf_name[i], wf_n[i]);
			for (int i = 0; i < WF_N; i++)
				k += snprintf(wb + k, sizeof wb - k, " last_%s=%u", wf_name[i], wf_last[i]);
			snprintf(wb + k, sizeof wb - k, " rerun=%u mkwrap_win=%u mkwrap_wait_us=%llu mkneed_max=%u cool_rep=%u wcool_next=%d cool_resets=%u\n",
				 rts_hook_n[RTH_RERUN], wf_mkwrap_win,
				 (unsigned long long)wiiu_tb_us(wf_mkwait_ticks), wf_mkneed_max,
				 wcool_cool_rep, wcool_next, wcool_resets);
			SysPrintf("%s", wb);
			for (int i = 0; i < WF_N; i++) wf_n[i] = 0;
			wf_mkwrap_win = 0; wf_mkwait_ticks = 0; wf_mkneed_max = 0; wcool_cool_rep = 0; wcool_resets = 0;
		}
		rts_hl_print();
		memset(rts_hook_n, 0, sizeof rts_hook_n); rts_gd_ev = rts_gd_ev_mf = 0;
		rts_n = rts_skip = rts_n_dstb = rts_n_dstb_skip = rts_n_rd = rts_n_gd = 0;
	} }
	{ static unsigned bff; if (gx2_wbfb && ++bff % 600 == 0)
		SysPrintf("[gx2w] bfb jobs=%u dstb_ops=%u serial_fallback=%u dl_refused=%u\n",
			  bfb_jobs, bfb_dstb_ops, bfb_serial_fb, bfb_dl_refused); }
	{ static unsigned swf; if (++swf % 600 == 0 && sw_on > 0) {
		SysPrintf("[gx2gpu] stage waits %u of %u checks, same-words skips %u, big %u, gpu copies %u; worker: half-full %u big %u vcopy-over-pending %u stgho=%u rrw=%u serwk=%u (600 replays)\n",
			sw_waits, sw_checks, sw_same, sw_big, sw_gcopies, sw_wk_ovf, sw_wk_big, sw_wk_vcpend, sw_stgho, sw_rrw, sw_serwk);
		sw_waits = sw_checks = sw_same = sw_big = sw_gcopies = sw_wk_ovf = sw_wk_big = sw_wk_vcpend = sw_stgho = sw_rrw = sw_serwk = 0; } }
	{ if (rtg_pend >= 0) rtgate_lost(rtg_pend); rtg_pend = -1; }
	const rtord_t *const rtp = rtord_prepass();
	if (rtp && rtord_chkf) { rto_st.fl_chkrep++; if (defer_prm_inv) rto_st.fl_dfr++; }
	for (int kk = 0; kk < rep_nops; kk++) {
		if (gx2w_failed) break;
		int o = rtp ? rtp->perm[kk] : kk;
		if (rtp) rto_st.drawn++;
		const GX2Op *op = &rep_ops[o];
		me->decl = 0; me->gopen = 0;
		if (op->kind == 1) {
			mk_px = 0; mk_ux0 = mk_uy0 = 1 << 20; mk_ux1 = mk_uy1 = -1; sw_armed = sw_need(op->bx, op->by, op->bx + op->bw, op->by + op->bh);
			marker_sync_rect(op->bx, op->by, op->bw, op->bh, op->mflags & 1, op->cov >= 0 ? rep_cov + op->cov : NULL, op->bh, op); sw_armed = 0;
			o_probe_rect(op->bx, op->by, op->bw, op->bh, op->mflags & 1);
			((GX2Op *)op)->icount = mk_px; ((GX2Op *)op)->sx = mk_ux0 | (mk_ux1 << 16); ((GX2Op *)op)->sy = mk_uy0 | (mk_uy1 << 16);
			ovr_kill_marker(op);
			ops_bound = 0;
			continue;
		}
		if (op->kind == 2) {
			if (!we_marshal() && sw_need(op->bx, op->by, op->bx + op->bw, op->by + op->bh)) {
				sw_flush_attrs(); sw_wait();
				sw_gpu_pend = 0;
			}
			if (we_marshal()) { if (sw_gpu_pend) sw_wk_vcpend++; } else sw_gpu_settle();
			vram_copy_op(op);
			ovr_kill_add(op->bx, op->by, op->bx + op->bw, op->by + op->bh);
			ops_bound = 0;
			continue;
		}
		const int rect_op = (op->mflags & 1024) != 0;
		const int rect_dead = rect_op ? rect_op_pre(op) : 0;
		if (ovr_kill_flush())
			ops_bound = 0;

		int ic = op->icount, e = o + 1;
		while (e < rep_nops &&
		       rep_ops[e].kind == 0 && !rect_op &&
		       (op->blend == 0 || !rep_bfb) &&
		       rep_ops[e].tex == op->tex &&
		       rep_ops[e].blend == op->blend &&
		       rep_ops[e].page_off == op->page_off &&
		       rep_ops[e].tw == op->tw &&
		       rep_ops[e].bpp == op->bpp &&
		       rep_ops[e].clutP == op->clutP &&
		       rep_ops[e].cw == op->cw &&
		       rep_ops[e].ch == op->ch &&
		       rep_ops[e].dx == op->dx &&
		       rep_ops[e].dy == op->dy &&
		       rep_ops[e].mflags == op->mflags &&
		       (!rtp || (kk + (e - o) < rep_nops && rtp->perm[kk + (e - o)] == e && !rtp->bst[e] && rtp->lvl[e] == rtp->lvl[o]))) {
			ic += rep_ops[e].icount;
			e++;
		}
		for (int k = o; k < e; k++) sw_add_op(&rep_ops[k]);
		int ofirst = o;
		o = e - 1;
		if (rtp) rto_st.drawn += (unsigned)(e - ofirst) - 1u;
		kk += e - 1 - ofirst;
		if (gx2_skip_cnt > 0) {
			static int skdone = 0;
			if (!skdone) {
				skdone = 1; }
			int sk = 0; for (int k = 0; k < gx2_skip_cnt; k++)
				if (gx2_skip[k] >= ofirst &&
					gx2_skip[k] < e) { sk = 1; break; }
			if (sk) { ops_bound = 0; continue; }
		}

		if (!ops_bound) {
			set_op_state();
			ops_bound = 1;
		}

		int vend = (e < rep_nops) ? rep_ops[e].v0 : rep_nv;
		uint32_t woff = op->page_off >> 1;
		uint32_t mode = (op->tex == NULL) ? 0u :
			(op->bpp == 2 ? 1u : op->bpp == 1u ? 2u : 3u);
		if (gx2_nocmk < 0) gx2_nocmk = 0;
		if (s_x10.on && !s_x10.armed) gx2_x10_miss(&s_x10, gx2_mskp, we_marshal(), gx2_nocmk > 0, op);
		if (gx2_nocmk) ;
		else if (op->mflags & 4) mode += 16u;
		else if (op->mflags & 1) mode += 4u;
		if (op->mflags & 2) mode += 8u;
		int dstfb_op = rep_bfb && op->blend != 0;
		uint32_t blcode = (op->tex != NULL || dstfb_op) ?
			(uint32_t)op->blend : 0u;
		if (dstfb_op) mode += 32u;
		int two = (op->tex != NULL && op->blend == 3 && !dstfb_op);
		int slim = !(op->mflags & (6 | 512)) && gx2_preval <= 0;
		float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f; int vcap = vend < GX2_MAX_VERTS ? vend : GX2_MAX_VERTS;
		float hdr[10], hdr2_9 = 0.0f;
		if (wiiu_gx2gpu_dcbz() && gx2_preval <= 0 && vcap > op->v0) {
			if (slim)
				dcbz_range(PRMB(o_sprm, 12) + op->v0 * 12,
					   PRMB(o_sprm, 12) + vcap * 12);
			else
				dcbz_range(PRMB(o_prm, 50) + op->v0 * 50,
					   PRMB(o_prm, 50) + vcap * 50);
			if (two)
				dcbz_range(PRMB(o_prm2, 50) + op->v0 * 50,
					   PRMB(o_prm2, 50) + vcap * 50);
		}
		if (gx2_preval <= 0) {
			float *p = hdr;
			p[0] = 2.0f / VRAM_W; p[1] = -2.0f / VRAM_H;
			p[2] = -1.0f;
			p[3] = 1.0f - (float)o_vyshift * (2.0f / VRAM_H);
			if (bias_on()) {
				p[2] += (-0.5f + GX2_EDGE_EPS) * p[0];
				p[3] += ( 0.5f - GX2_EDGE_EPS) * p[1];
			}
			p[4] = (float)((woff & 1023) | GX2_TW_PMX(op->tw));
			p[5] = (float)((woff >> 10) | GX2_TW_PMY(op->tw));
			p[6] = (float)(op->clutP & 1023);
			p[7] = (float)(op->clutP >> 10);
			p[8] = (float)mode;
			p[9] = (float)(blcode |
				((op->mflags & 8) << 1) |
				((op->mflags & 16) << 1) |
				((op->mflags & 32) << 3) |
				((op->mflags & 64) << 4) |
				((op->mflags & 128) << 4) |
				((op->mflags & 256) << 1) |
				((op->mflags & 512) << 5) |
				gx2_scale_bits() | texgrid_bits() | mgen_bits |
				(rect_dead ? 65536u : 0u));
			hdr2_9 = (float)(5u | ((op->mflags & 8) << 1) |
				((op->mflags & 16) << 1) |
				((op->mflags & 32) << 3) |
				((op->mflags & 64) << 4) |
				((op->mflags & 128) << 4) |
				((op->mflags & 256) << 1) |
				((op->mflags & 512) << 5) |
				gx2_scale_bits() | texgrid_bits() | mgen_bits);
		}
		for (int v = op->v0; v < vcap; v++) {
			if (gx2_preval <= 0) {
				float *p = slim ? PRMB(o_sprm, 12) + v * 12
					: PRMB(o_prm, 50) + v * 50;
				memcpy(p, hdr, sizeof hdr);
				if (op->mflags & 2)
					memcpy(p + 10, rep_qd + v * 32, 128);
				else if (op->mflags & (4 | 512))
					memcpy(p + 10, rep_qd + v * 32, 32);
				if (op->mflags & 128)
					memcpy(p + 42, rep_qs + v * 8, 32);
				if (two) {
					float *q = PRMB(o_prm2, 50) + v * 50;
					memcpy(q, p, slim ? 40 : 200);
					q[9] = hdr2_9;
				}
			}
			float vx = rep_xy[v * 2], vy = rep_xy[v * 2 + 1];
			if (vx < bx0) bx0 = vx;
			if (vx > bx1) bx1 = vx;
			if (vy < by0) by0 = vy;
			if (vy > by1) by1 = vy;
		}
		{
		  static const int s_nouvf = 0;
		  if (gx2_preval <= 0 && gx2_hshift && !s_nouvf && op->tex != NULL && !(op->mflags & (2 | 512)))
			uvdir_flags(op, slim ? PRMB(o_sprm, 12) : PRMB(o_prm, 50), slim ? 12 : 50, vcap); }
		if (vend > op->v0 && gx2_preval <= 0) {
			int vhi = vend < GX2_MAX_VERTS ? vend : GX2_MAX_VERTS;
			if (slim) {
				if (defer_prm_inv) {
					rtord_fl(0, &slim_i0, &slim_i1, op->v0, vhi);
				} else
					attr_flush_inv_xk(
						PRMB(o_sprm, 12) + op->v0 * 12, (vend - op->v0), 48);
				bmp_or(o_slim_v, GX2_MAX_VERTS / 32,
					op->v0, 0,
					vend < GX2_MAX_VERTS ? vend :
						GX2_MAX_VERTS, 1);
			} else if (defer_prm_inv) {
				rtord_fl(1, &prm_i0, &prm_i1, op->v0, vhi);
			} else {
				attr_flush_inv_xk(
					PRMB(o_prm, 50) + op->v0 * 50, (vend - op->v0), 200);
			}
			if (two) {
				if (defer_prm_inv) {
					rtord_fl(2, &prm2_i0, &prm2_i1, op->v0, vhi);
				} else
					attr_flush_inv_xk(
						PRMB(o_prm2, 50) + op->v0 * 50, (vend - op->v0), 200);
			}
		}
		float umin = 1e9f, vmin = 1e9f, umax = -1e9f, vmax = -1e9f;
		if (op->tex != NULL) {
			for (int m = ofirst; m < e; m++) {
				const float *b = o_uvb[m]; if (b[0] >= 1e9f) continue;
				if (b[0] < umin) umin = b[0];
				if (b[1] > umax) umax = b[1];
				if (b[2] < vmin) vmin = b[2];
				if (b[3] > vmax) vmax = b[3];
			}
		}
		const float rbx0 = bx0, rby0 = by0, rbx1 = bx1, rby1 = by1;
		int ccx = op->dx, ccy = op->dy;
		int ccw = op->cw, cch = op->ch;
		if (ccx < 0) ccx = 0;
		if (ccy < 0) ccy = 0;
		if (ccx + ccw > VRAM_W) ccw = VRAM_W - ccx;
		if (ccy + cch > VRAM_H) cch = VRAM_H - ccy;
		if (bx0 < (float)ccx) bx0 = (float)ccx;
		if ((float)(ccx + ccw) < bx1) bx1 = (float)(ccx + ccw);
		if (by0 < (float)ccy) by0 = (float)ccy;
		if ((float)(ccy + cch) < by1) by1 = (float)(ccy + cch);

		uint32_t px = woff & 1023, py = woff >> 10;
		if (op->tex != NULL && fb_x0 >= 0 && vend > op->v0) {
			int sh = (op->bpp == 0) ? 2 : (op->bpp == 1) ? 1 : 0;
			int sx0 = (int)px + ((int)floorf(umin * 256.0f) >> sh);
			int sx1 = (int)px + ((int)floorf(umax * 256.0f) >> sh) + 1;
			int sy0 = (int)py + (int)floorf(vmin * 256.0f);
			int sy1 = (int)py + (int)floorf(vmax * 256.0f) + 1;
			int clx = op->clutP & 1023,
			    cly = op->clutP >> 10,
			    cw = (op->bpp == 1) ? 256 : 16;
			if (sx0 < 0) sx0 = 0; if (sy0 < 0) sy0 = 0;
			if (sx1 > VRAM_W) sx1 = VRAM_W;
			if (sy1 > VRAM_H) sy1 = VRAM_H;
			int ca = clx < 0 ? 0 : clx, cb = cly < 0 ? 0 : cly;
			int cc = clx + cw > VRAM_W ? VRAM_W : clx + cw;
			int cd = cly + 1 > VRAM_H ? VRAM_H : cly + 1;
			int ix0 = VRAM_W, iy0 = VRAM_H, ix1 = -1, iy1 = -1;
			if (gx2_nofb <= 0) {
				if (sx1 > sx0 && sy1 > sy0 &&
				    fb_unsynced_any(sx0, sy0, sx1, sy1)) {
					ix0 = sx0 > fb_x0 ? sx0 : fb_x0;
					iy0 = sy0 > fb_y0 ? sy0 : fb_y0;
					ix1 = sx1 < fb_x1 ? sx1 : fb_x1;
					iy1 = sy1 < fb_y1 ? sy1 : fb_y1;
				}
				if (op->bpp != 2 && cc > ca && cd > cb &&
				    fb_unsynced_any(ca, cb, cc, cd)) {
					int a = clx > fb_x0 ? clx : fb_x0;
					int b = cly > fb_y0 ? cly : fb_y0;
					int c = clx + cw < fb_x1
						? clx + cw : fb_x1;
					int d = cly + 1 < fb_y1
						? cly + 1 : fb_y1;
					if (a < ix0) ix0 = a;
					if (b < iy0) iy0 = b;
					if (c > ix1) ix1 = c;
					if (d > iy1) iy1 = d;
				}
			}
			if (ix1 >= 0) {
				if (rtp && !rtp->bst[ofirst]) rto_st.fbq_unpin++;
				if (gx2_fbquad > 0) {
					fb_feedback_quad(ix0, iy0, ix1, iy1);
				} else {
					fb_feedback_sync(ix0, iy0, ix1, iy1);
					if (ix0 <= fb_x0 && iy0 <= fb_y0 &&
					    ix1 >= fb_x1 && iy1 >= fb_y1)
						fb_x0 = -1;
				}
			}
		}

		if (op->tex != NULL && vend > op->v0 && op->icount >= 3 &&
		    !dstfb_op && gx2_norep <= 0) {
			int fenced = 0;
			for (int t = 0; t + 2 < op->icount; t += 3) {
				int a = rep_idx[op->iofs + t],
				    b = rep_idx[op->iofs + t + 1],
				    c = rep_idx[op->iofs + t + 2];
				if (a >= vend || b >= vend || c >= vend ||
				    a < op->v0 || b < op->v0 || c < op->v0)
					continue;
				if (we_marshal()) {
					if (!fenced) {
						(void)we_ent(WE_DD);
						fenced = 1;
					}
					we_ent_t *e = we_ent(WE_CB);
					if (e) {
						e->av[0] = WCB_REP_TRI;
						e->av[1] = (uint32_t)op;
						e->av[2] = a; e->av[3] = b;
						e->av[4] = c;
						e->av[5] = we_fu((float)px);
						e->av[6] = we_fu((float)py);
					}
				} else
					fb_rep_tri(op, a, b, c,
						(float)px, (float)py, &fenced);
			}
		}
		{
			int bl = (dstfb_op ||
				(op->tex != NULL && op->blend == 3)) ? 0 :
				op->blend;
			int bt = op->tex != NULL;
			if (s_opsc_dirty || bl != s_opsc_blend ||
			    bt != s_opsc_btex) {
				set_blend(bl, bt);
				s_opsc_blend = bl; s_opsc_btex = bt;
			}
			if (s_opsc_dirty || bt != s_opsc_atest) {
				GX2SetAlphaTest(bt ? GX2_TRUE : GX2_FALSE,
					GX2_COMPARE_FUNC_GREATER, 0.0f);
				s_opsc_atest = bt;
			}
		}
		if (mk_i0 >= 0 &&
		    (float)mk_ux1 > bx0 && (float)mk_ux0 < bx1 &&
		    (float)mk_uy1 > by0 && (float)mk_uy0 < by1)
			marker_batch_draw();
		{
			int cx = op->dx, cy = op->dy + o_vyshift,
			    ccw = op->cw, cch = op->ch;
			if (cx < 0) { ccw += cx; cx = 0; }
			if (cy < 0) { cch += cy; cy = 0; }
			if (cx + ccw > VRAM_W) ccw = VRAM_W - cx;
			if (cy + cch > VRAM_H) cch = VRAM_H - cy;
			if (ccw < 0) ccw = 0;
			if (cch < 0) cch = 0;
			int sx = cx * gx2_hires, sy = cy * gx2_vres,
			    sw = ccw * gx2_hires, sh = cch * gx2_vres;
			if (s_opsc_dirty || sx != s_opsc_sc[0] ||
			    sy != s_opsc_sc[1] || sw != s_opsc_sc[2] ||
			    sh != s_opsc_sc[3] || v1s_sci_stale(me, sx, sy, sw, sh)) {
				GX2SetScissor((uint32_t)sx, (uint32_t)sy,
					(uint32_t)sw, (uint32_t)sh);
				v1s_sc_tot++;
				s_opsc_sc[0] = sx; s_opsc_sc[1] = sy;
				s_opsc_sc[2] = sw; s_opsc_sc[3] = sh;
			}
		}
		s_opsc_dirty = 0;
		{	int c = (mode & 16u) ? 4 : (mode & 8u) ? 3 :
				(mode & 32u) ? 1 : (mode & 4u) ? 2 : 0;
			float aw = bx1 - bx0, ah = by1 - by0;
			s_opmix_n[c]++;
			if (aw > 0 && ah > 0)
				s_opmix_area[c] += (uint64_t)(aw * ah);
		}
		if (gx2_v1skip > 0 && gx2_hotp) {
			const unsigned long long _v1t0 = gx2_v1sprof > 0 ? wiiu_tb_now() : 0; me->decl = 1;
			if (!rect_op) {
				if (vend > vcap) ovl_fill(&v1s_ovm);
				else {
					v1s_shadow_t *const gs = me;
					gs->gb[0] = rbx0; gs->gb[1] = rby0; gs->gb[2] = rbx1; gs->gb[3] = rby1; gs->gysh = o_vyshift; gs->gopen = 1;
					v1s_mark_group(gs);
				}
			}
			if (gx2_v1sprof > 0) { const uint64_t _d = wiiu_tb_now() - _v1t0; v1p_mark_tk += _d; }
			v1p_mark_n++; }
		int v1vo = 0;
		if (gx2_opfast > 0) {
			const int twop = (op->tw & 1u) != 0;
			const GX2PixelShader *want = (twop || (mode & 24u)) ? o_ps :
				(mode & 32u) ? o_psf : o_psfn;
			float vaw = bx1 - bx0, vah = by1 - by0;
			uint64_t ar = (vaw > 0 && vah > 0) ? (uint64_t)(vaw * vah) : 0;
			{ const int g = gx2_v1x_gate(mode, op->blend, op->mflags, op->tw, texgrid_bits() != 0,
					gx2_opv1 > 0, gx2_opv1b, gx2_opv1t);
			  s_v1_n_all++; s_v1_area_all += ar;
			  if (g == V1X_V1) { want = o_psv1; s_v1_n++; s_v1_area += ar;
			    if (gx2_v1skip > 0 && gx2_hotp) {
				const float uvb[4] = { umin, umax, vmin, vmax };
				const unsigned long long _v1c0 = gx2_v1sprof > 0 ? wiiu_tb_now() : 0;
				const int k = v1s_unproven ? OVL_PAR : ovl_choose(&v1s_ovm, &ovr_r2m, woff, op->clutP, uvb, o_vyshift);
				if (gx2_v1sprof > 0) { const uint64_t _d = wiiu_tb_now() - _v1c0; v1p_choose_tk += _d; }
				v1p_choose_n++; if (gx2_v1sxchk > 0 && !v1s_unproven) v1s_xchk(woff, op->clutP, uvb, k, 0); v1s_n[k]++;
				if (gx2_v1sdry > 0) { } else if (k == OVL_VRAM) { want = o_psv1sv; v1vo = 1; } else if (k == OVL_NR2) want = o_psv1sn;
			    } }
			  else if (g == V1X_B) { want = o_psv1b; s_v1x_b++; }
			  else if (g == V1X_T) { want = o_psv1t; s_v1x_t++; }
			  else if (g == V1X_BT) { want = o_psv1bt; s_v1x_bt++; }
			  else if (mode == 2u) {
				s_v1e_all++;
				if (gx2_v1e_gate(mode, op->blend, op->mflags, op->tw, texgrid_bits() != 0, gx2_opv1e > 0)) {
					want = o_psv1e; s_v1e_n++; s_v1e_area += ar;
				}
			  } }
			{ const int e = gx2_v0m_gate(mode, op->tw, 1, gx2_opv0d);
			  if (e != V0M_NONE) {
				s_v0m_e++; s_v0m_area += ar;
				if (gx2_opv0m > 0) { want = o_psv0m; s_v0m_t++; }
				if (gx2_v0mh_gate(e, mode, op->blend, op->mflags, 1)) {
					s_v0mh_e++;
					if (gx2_opv0m > 0 && gx2_opv0mh > 0 && gx2_preval <= 0) { want = o_psv0mh; s_v0mh_t++; s_v0mh_ops += (uint32_t)(o + 1 - ofirst); s_v0mh_area += ar; }
				}
			  } }
			if (gx2_u0_gate(mode, op->tex == NULL, op->tw, 1)) {
				s_u0_e++;
				if (gx2_opu0 > 0 && gx2_preval <= 0) { want = o_psu0; s_u0_t++; s_u0_ops += (uint32_t)(o + 1 - ofirst); s_u0_area += ar; }
			}
			if (mode == 35u && op->blend >= 1 && op->blend <= 4) {
				const int tgx = texgrid_bits() != 0;
				const int why = gx2_v1fa_why(mode, op->blend, op->mflags, op->tw, tgx);
				const int bandc = why == 1 && gx2_v1fab_gate(mode, op->blend, op->mflags, op->tw, tgx, 1, 1);
				s_v1fa_d35++;
				if (why == 0 || bandc) {
					const int bd = bandc;
					GX2PixelShader *const fwant = bd ? o_psv1fab : o_psv1fa;
					GX2PixelShader *const fsv = bd ? o_psv1fabsv : o_psv1fasv, *const fsn = bd ? o_psv1fabsn : o_psv1fasn;
					s_v1fa_e++; s_v1fa_area += ar; if (bd) { s_v1fab_e++; s_v1fab_area += ar; }
					if (bd ? gx2_opv1fab > 0 : gx2_opv1fa > 0) { want = fwant; s_v1fa_t++; if (bd) s_v1fab_t++;
					  if (gx2_v1fas > 0 && gx2_v1skip > 0 && gx2_hotp) {
						const float uvb[4] = { umin, umax, vmin, vmax };
						const int k = v1s_unproven ? OVL_PAR : ovl_choose(&v1s_ovm, &ovr_r2m, woff, op->clutP, uvb, o_vyshift);
						v1fas_n[k]++; if (bd) v1fab_n[k]++; if (gx2_v1sxchk > 0 && !v1s_unproven) v1s_xchk(woff, op->clutP, uvb, k, 1);
						if (gx2_v1sdry > 0) { } else if (k == OVL_VRAM) { want = fsv; v1vo = 1; } else if (k == OVL_NR2) want = fsn;
						if (gx2_v1fx > 0 && gx2_v1sdry <= 0 && k == OVL_VRAM) {
							const int dth = (op->mflags & 32u) != 0, k4 = gx2_scale_k4();
							want = o_psv1fx[bd][k4 ? (dth ? 1 : 2) : 0];
							s_v1fx_t++; if (k4) s_v1fx_k4++; if (dth) s_v1fx_dith++; if (bd) s_v1fx_band++;
						}
					  } }
				} else if (why == 1 && (op->mflags & ~V1FAB_MF_OK)) { s_v1fa_rej_mf |= op->mflags & ~V1FAB_MF_OK; s_v1fa_mfn++; }
				else if (why == 1) { if (op->tw & 1u) s_v1fa_rej_tw++; else s_v1fa_rej_tg++; }
				else if (why == 2) s_v1fa_rej_tw++;
				else if (why == 3) s_v1fa_rej_tg++;
			}
			if (twop) { if (want == o_ps) s_tw_ubershader++; else if (want != o_psv1t && want != o_psv1bt) s_tw_variant++; if (want == o_psv1) s_tw_v1++; }
			if (want != s_ps_cur) {
				GX2SetPixelShader((GX2PixelShader *)want);
				s_ps_cur = want;
				v1s_sw++; v1s_sw_tot++;
			}
		}
		GX2SetAttribBuffer(3,
			slim ? PRMSZ(o_sprm, 12) : PRMSZ(o_prm, 50),
			slim ? 48 : 200,
			slim ? PRMB(o_sprm, 12) : PRMB(o_prm, 50));
		if (rect_op && !rect_dead)
			GX2SetTargetChannelMasks(GX2_CHANNEL_MASK_RGBA,
				(GX2ChannelMask)0,
				mskp_on ? GX2_CHANNEL_MASK_R : (GX2ChannelMask)0,
				(GX2ChannelMask)0, (GX2ChannelMask)0,
				(GX2ChannelMask)0, (GX2ChannelMask)0,
				(GX2ChannelMask)0);
		rts_op_t ro; ro.nr = 0; ro.unk = 0; ro.hasw = 0; ro.nw = 0; ro.nwfar = 0; ro.part = vend > vcap;
		if (rts_track) {
			if (!(vend > op->v0 && bx1 > bx0 && by1 > by0)) {
				ro.nw = 1;
				if (vend > op->v0 && vend <= GX2_MAX_VERTS) {
					int cx = op->dx, cy = op->dy + o_vyshift, sw = op->cw, sh = op->ch;
					if (cx < 0) { sw += cx; cx = 0; }
					if (cy < 0) { sh += cy; cy = 0; }
					if (cx + sw > VRAM_W) sw = VRAM_W - cx;
					if (cy + sh > VRAM_H) sh = VRAM_H - cy;
					if (sw > 0 && sh > 0 &&
					    (rbx1 <= (float)cx - 1.0f || rbx0 >= (float)(cx + sw) + 1.0f ||
					     rby1 + (float)o_vyshift <= (float)cy - 1.0f || rby0 + (float)o_vyshift >= (float)(cy + sh) + 1.0f))
						ro.nwfar = 1;
				}
			}
			else {
				int rb0 = (int)floorf(bx0), rb1 = (int)ceilf(bx1);
				int rc0 = (int)floorf(by0), rc1 = (int)ceilf(by1);
				if (rb0 < 0) rb0 = 0; if (rb1 > VRAM_W) rb1 = VRAM_W;
				if (rc0 < 0) rc0 = 0; if (rc1 > VRAM_H) rc1 = VRAM_H;
				if (rb1 > rb0 && rc1 > rc0) {
					ro.hasw = 1;
					ro.w[0] = rb0; ro.w[1] = rc0; ro.w[2] = rb1; ro.w[3] = rc1;
				} else ro.nw = 1;
			}
			if (gx2_rtsync_read > 0 && op->tex != NULL && !(v1vo && gx2_rts0 > 0)) {
				if (umin >= 1e9f || !ro.hasw) ro.unk = 1;
				else {
					int rsh = (op->bpp == 0) ? 2 : (op->bpp == 1) ? 1 : 0;
					int tx0 = (int)px + ((int)floorf(umin * 256.0f) >> rsh);
					int tx1 = (int)px + ((int)floorf(umax * 256.0f) >> rsh) + 1;
					int ty0 = (int)py + (int)floorf(vmin * 256.0f);
					int ty1 = (int)py + (int)floorf(vmax * 256.0f) + 1;
					if (tx0 < 0 || ty0 < 0 || tx1 > VRAM_W || ty1 > VRAM_H)
						ro.unk = 1;
					else {
						ro.r[ro.nr][0] = tx0; ro.r[ro.nr][1] = ty0;
						ro.r[ro.nr][2] = tx1; ro.r[ro.nr][3] = ty1; ro.nr++;
					}
					if (op->bpp != 2) {
						int clx = op->clutP & 1023, cly = op->clutP >> 10;
						int cwd = (op->bpp == 1) ? 256 : 16;
						if (clx + cwd > VRAM_W || cly >= VRAM_H) ro.unk = 1;
						else {
							ro.r[ro.nr][0] = clx; ro.r[ro.nr][1] = cly;
							ro.r[ro.nr][2] = clx + cwd; ro.r[ro.nr][3] = cly + 1;
							ro.nr++;
						}
					}
				}
			}
			if (gx2_rtsync_read > 0 && ((op->mflags & 5) == 1 ||
			    ((op->mflags & 5) && mskp_on && gx2_hires > 1))) {
				if (!ro.hasw) ro.unk = 1;
				else {
					ro.r[ro.nr][0] = ro.w[0]; ro.r[ro.nr][1] = ro.w[1];
					ro.r[ro.nr][2] = ro.w[2]; ro.r[ro.nr][3] = ro.w[3]; ro.nr++;
				}
			}
		}
		if (!gx2_noprime_eff()) {
			rts_wmode = 2;
			GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 0, 0, 1);
			o_ndraws++; }
		if (bfbp_act) bfbp_pre(op, bx0, by0, bx1, by1);
		if (gx2_trisplit > 0) {
			for (int t = 0; t + 2 < ic; t += 3) { rts_arm(&ro, dstfb_op);
				GX2DrawIndexedEx(GX2_PRIMITIVE_MODE_TRIANGLES, 3,
					GX2_INDEX_TYPE_U16, draw_idx + op->iofs + t, 0, 1);
				o_ndraws++;
			}
		} else if (gx2_chunk > 0) {
			for (int t = 0; t < ic; t += gx2_chunk) { int n = ic - t; if (n > gx2_chunk) n = gx2_chunk;
				rts_arm(&ro, dstfb_op);
				GX2DrawIndexedEx(GX2_PRIMITIVE_MODE_TRIANGLES, n,
					GX2_INDEX_TYPE_U16, draw_idx + op->iofs + t, 0, 1);
				o_ndraws++;
			}
		} else if (gx2_imm > 0) {
			rts_arm(&ro, dstfb_op);
			GX2DrawIndexedImmediateEx(GX2_PRIMITIVE_MODE_TRIANGLES, ic,
				GX2_INDEX_TYPE_U16, draw_idx + op->iofs, 0, 1);
			o_ndraws++;
		} else if (dstfb_op) {
			if (vend > op->v0 && bx1 > bx0 && by1 > by0) {
				int sb0 = (int)floorf(bx0 + 0.5f),
				    sb1 = (int)floorf(bx1 + 0.5f);
				int sc0 = (int)floorf(by0 + 0.5f),
				    sc1 = (int)floorf(by1 + 0.5f);
				if (sb0 < 0) sb0 = 0;
				if (sb1 > VRAM_W) sb1 = VRAM_W;
				if (sc0 < 0) sc0 = 0;
				if (sc1 > VRAM_H) sc1 = VRAM_H;
				fb_dstfb_sync(sb0, sc0, sb1, sc1);
				if (slim)
					GX2SetAttribBuffer(3, PRMSZ(o_sprm, 12),
						48, PRMB(o_sprm, 12));
			}
			if (zdraw_ok(ic)) {
			if (we_marshal()) {
				if (!bfb_job_seen) { bfb_job_seen = 1; bfb_jobs++; }
				bfb_dstb_ops++;
			}
			rts_arm(&ro, 1);
			GX2DrawIndexedEx(GX2_PRIMITIVE_MODE_TRIANGLES, ic,
				GX2_INDEX_TYPE_U16, draw_idx + op->iofs, 0, 1);
			o_ndraws++; }
		} else {
			if (gx2_noidx > 0 || zdraw_ok(ic))
				rts_arm(&ro, 0);
			if (gx2_noidx > 0)
				GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES,
					vend - op->v0, op->v0, 1);
			else if (zdraw_ok(ic))
				GX2DrawIndexedEx(GX2_PRIMITIVE_MODE_TRIANGLES, ic,
					GX2_INDEX_TYPE_U16, draw_idx + op->iofs, 0, 1);
			o_ndraws++;
		}
		if (gx2_ddraw > 0) {
			if (!gx2_nodfrinv) sw_flush_attrs();
			GX2DrawDone();
		}
		o_probe(op, 'A', vend);

		if (op->tex != NULL && op->blend == 3 && !dstfb_op) {
			GX2SetAttribBuffer(3, PRMSZ(o_prm2, 50), 200, PRMB(o_prm2, 50));
			set_blend(3, 1);
			s_opsc_blend = 3; s_opsc_btex = 1;
			if (zdraw_ok(ic)) {
				rts_arm(&ro, 0);
				GX2DrawIndexedEx(GX2_PRIMITIVE_MODE_TRIANGLES, ic,
					GX2_INDEX_TYPE_U16, draw_idx + op->iofs, 0, 1);
			}
			o_ndraws++;
			GX2SetAttribBuffer(3,
				slim ? PRMSZ(o_sprm, 12) : PRMSZ(o_prm, 50),
				slim ? 48 : 200,
				slim ? PRMB(o_sprm, 12) : PRMB(o_prm, 50));
			if (gx2_ddraw > 0) {
				if (!gx2_nodfrinv) sw_flush_attrs();
				GX2DrawDone();
			}
			o_probe(op, 'B', vend);
		}
		if (bfbp_act) bfbp_post(op, ofirst, e - 1, dstfb_op, mode, blcode);
		if (rect_op && !rect_dead)
			mskp_rt(mskp_on);
		int rt_mb = rtp != NULL;
		for (int k = ofirst; rt_mb && k < e; k++) rt_mb = rtp->in[k].bbok;
		if (rt_mb) {
			for (int k = ofirst; k < e; k++)
				if (rtp->in[k].prok) rtord_book(&rep_ops[k], rtp->in[k].pr);
			if (e - ofirst > 1) rto_st.split_g++;
		} else if (vend > op->v0 && bx1 > bx0 && by1 > by0) {
			int pb0 = (int)floorf(bx0 + 0.5f),
			    pb1 = (int)floorf(bx1 + 0.5f);
			int qc0 = (int)floorf(by0 + 0.5f),
			    qc1 = (int)floorf(by1 + 0.5f);
			if (pb0 < 0) pb0 = 0;
			if (pb1 > VRAM_W) pb1 = VRAM_W;
			if (qc0 < 0) qc0 = 0;
			if (qc1 > VRAM_H) qc1 = VRAM_H;
			if (op->tex == NULL && !(op->mflags & 1))
				bmp_andn(fb_stpmap, VRAM_W / 32,
					 pb0, qc0, pb1, qc1);
			mf_dirty(pb0, qc0, pb1, qc1);
			fb_unsynced_set(pb0, qc0, pb1, qc1);
			if (fb_x0 < 0) {
				fb_x0 = pb0; fb_y0 = qc0;
				fb_x1 = pb1; fb_y1 = qc1;
			} else {
				if (pb0 < fb_x0) fb_x0 = pb0;
				if (qc0 < fb_y0) fb_y0 = qc0;
				if (pb1 > fb_x1) fb_x1 = pb1;
				if (qc1 > fb_y1) fb_y1 = qc1;
			}
		}
		if (vend > op->v0 && po_x1 > po_x0 && !rect_op &&
		    gx2_nopoison <= 0)
			sync_poison_rect((int)bx0 - 1, (int)by0 - 1,
				(int)bx1 + 2, (int)by1 + 2);
	}
	me->decl = 0; me->gopen = 0; if (slim_i0 >= 0) dfr_flush(0, slim_i0, slim_i1);
	if (prm_i0 >= 0) dfr_flush(1, prm_i0, prm_i1);
	if (prm2_i0 >= 0) dfr_flush(2, prm2_i0, prm2_i1);

	marker_batch_draw();
	ovr_flush();
	ovr_kill_flush();
	gv_flush_dirty();
	rtord_gate_end(rtp != NULL);
	fb_syncs = 0; fb_nswap = 0; o_ovr_pts = o_ovr_fl = 0; o_ovr_site[0]=o_ovr_site[1]=o_ovr_site[2]=o_ovr_site[3]=o_ovr_site[4]=o_ovr_site[5]=0;
	o_ovr_cpu_y0 = OVR_H * gx2_vres; o_ovr_cpu_y1 = -1;
	{
		uint64_t _tot = wiiu_tb_us(wiiu_tb_now() - rp_t0);
		{	static unsigned s_v1kn;
			if ((++s_v1kn & 63) == 0 && s_v1_n_all) {
				if (gx2_v1skip > 0) {
					unsigned live = 0;
					for (unsigned i = 0; i < OVL_NWORDS; i++) live += (unsigned)__builtin_popcount(v1s_ovm.f[i]);
					SysPrintf("[v1skip] on: V1 groups %u: vram %u nr2 %u par %u; undeclared overlay draws %u; unproven %d; map live cells %u of %u; ps switches %u (64 replays)%s\n",
						s_v1_n, v1s_n[OVL_VRAM], v1s_n[OVL_NR2], v1s_n[OVL_PAR], v1s_undecl, v1s_unproven, live, OVL_CW * OVL_CH, v1s_sw, gx2_v1sdry > 0 ? " dry=1" : "");
				} else
					SysPrintf("[v1skip] off: V1 groups %u all par (64 replays)\n", s_v1_n);
				if (gx2_v1sxchk > 0) {
					SysPrintf("[v1skip] xchk: groups %u mismatches %u (must be 0)\n", xk_groups, xk_bad);
				} if (gx2_v1fas > 0) { SysPrintf("[v1skip] V1fa groups %u: vram %u nr2 %u par %u (64 replays) band vram %u nr2 %u par %u%s\n", v1fas_n[0] + v1fas_n[1] + v1fas_n[2], v1fas_n[OVL_VRAM], v1fas_n[OVL_NR2], v1fas_n[OVL_PAR], v1fab_n[OVL_VRAM], v1fab_n[OVL_NR2], v1fab_n[OVL_PAR], gx2_v1sdry > 0 ? " dry=1" : ""); if (gx2_v1sxchk > 0) {
						SysPrintf("[v1skip] xchk V1fa: groups %u mismatches %u (must be 0)\n", xk_fa_groups, xk_fa_bad);
					} v1fas_n[0] = v1fas_n[1] = v1fas_n[2] = 0; v1fab_n[0] = v1fab_n[1] = v1fab_n[2] = 0; } v1s_n[0] = v1s_n[1] = v1s_n[2] = 0; v1s_sw = 0;
			} }
		{	static unsigned s_v1pn;
			if ((++s_v1pn & 63) == 0 && s_v1_n_all) {
				SysPrintf("[opv1] %s: groups %u of %u, area %u%% (64 replays)\n", gx2_opv1 > 0 ? "on" : "off",
					s_v1_n, s_v1_n_all, (unsigned)(s_v1_area_all ? s_v1_area * 100 / s_v1_area_all : 0));
				s_v1_n = s_v1_n_all = 0; s_v1_area = s_v1_area_all = 0;
			} }
		{	static unsigned s_v0mn;
			if ((++s_v0mn & 63) == 0 && s_v0m_e) {
				SysPrintf("[v0m] eligible=%u taken=%u area=%llu psxpx (%s, 64 replays)\n", s_v0m_e, s_v0m_t,
					(unsigned long long)s_v0m_area, gx2_opv0m > 0 ? "on" : "off");
				s_v0m_e = s_v0m_t = 0; s_v0m_area = 0;
			} }
		{	static unsigned s_untexn;
			if ((++s_untexn & 63) == 0 && (s_u0_e || s_v0mh_e)) untex_print("64 replays"); }
		{	static unsigned s_v1fan;
			if ((++s_v1fan & 63) == 0 && s_v1fa_d35) {
				v1fa_print("64 replays");
			} }
		{	static unsigned s_v1en;
			if ((++s_v1en & 63) == 0 && (s_v1e_all || s_v1e_n)) {
				SysPrintf("[opv1e] %s: groups %u of %u mode-2, area %llu psxpx (64 replays)\n", gx2_opv1e > 0 ? "on" : "off",
					s_v1e_n, s_v1e_all, (unsigned long long)s_v1e_area);
				s_v1e_n = s_v1e_all = 0; s_v1e_area = 0;
			} }
		{	static unsigned s_v1xn;
			if (gx2_opv1b >= 0 && (++s_v1xn % 600) == 0) {
				SysPrintf("[v1x] b=%u t=%u bt=%u (%s%s, 600 replays)\n", s_v1x_b, s_v1x_t, s_v1x_bt,
					gx2_opv1b > 0 ? "band on" : "band off", gx2_opv1t > 0 ? " win on" : " win off");
				s_v1x_b = s_v1x_t = s_v1x_bt = 0;
			} }
		{	static unsigned s_k1pn;
			if ((++s_k1pn & 63) == 0 && gx2_k1 >= 0) {
				SysPrintf("[k1] %s: whole-rect marker dead-flag fills %u, px %llu, half-0 kills skipped %u (64 replays)\n", gx2_k1 > 0 ? "on" : "off", k1_n, k1_px, k1_skips);
				k1_n = 0; k1_px = 0; k1_skips = 0;
			} }
		{	static unsigned s_mkwn;
			if (++s_mkwn % 600 == 0)
				SysPrintf("[mkwrap] wraps=%u mkfc=%u\n", mk_wraps, mkfc_n);
			if (s_x10.on && s_mkwn % 600 == 0)
				SysPrintf("[x10] streams=%u armed=%u unarmed_streams=%u miss=%u\n", s_x10.streams, s_x10.arms, s_x10.unarmed, s_x10.miss);
		}
		{	static unsigned s_mixn;
			if ((++s_mixn & 63) == 0) {
				uint64_t t = 0;
				for (int c = 0; c < 5; c++) t += s_opmix_area[c];
				if (t) SysPrintf("[opmix] area%% fn=%u f=%u mchk=%u "
					"qwalk=%u snap=%u  groups fn=%u f=%u mchk=%u "
					"qwalk=%u snap=%u\n",
					(unsigned)(s_opmix_area[0] * 100 / t),
					(unsigned)(s_opmix_area[1] * 100 / t),
					(unsigned)(s_opmix_area[2] * 100 / t),
					(unsigned)(s_opmix_area[3] * 100 / t),
					(unsigned)(s_opmix_area[4] * 100 / t),
					s_opmix_n[0], s_opmix_n[1], s_opmix_n[2],
					s_opmix_n[3], s_opmix_n[4]);
				memset(s_opmix_area, 0, sizeof s_opmix_area);
				memset(s_opmix_n, 0, sizeof s_opmix_n);
			}
		}
		if (gx2_v1skip > 0) {
			static uint64_t s_p_mark, s_p_choose, s_p_guard, s_p_job;
			static unsigned s_p_mn, s_p_cn, s_p_gn, s_p_k, s_p_sw0, s_p_sc0, s_p_sat0, s_p_mk0, s_p_fa0, s_p_fi0;
			s_p_mark += v1p_mark_tk; s_p_mn += v1p_mark_n;
			s_p_choose += v1p_choose_tk; s_p_cn += v1p_choose_n;
			s_p_job += _tot;
			if (++s_p_k >= 64) {
				for (int c = 0; c < 3; c++) {
					s_p_guard += v1s_prof_g_tk[c]; s_p_gn += v1s_prof_g_n[c];
					v1s_prof_g_tk[c] = 0; v1s_prof_g_n[c] = 0;
				}
					SysPrintf("[v1sprof] 64 replays (timers off): marked n %u/replay choose n %u/replay guard n %u/replay job %uus/replay swV1 %u/replay scissor %u/replay satskip %u/replay (marks %u/replay) choose-coarse %u/replay choose-fine %u/replay%s\n",
						s_p_mn / 64, s_p_cn / 64, s_p_gn / 64,
						(unsigned)(s_p_job / 64), (v1s_sw_tot - s_p_sw0) / 64, (v1s_sc_tot - s_p_sc0) / 64,
						(ovl_st_sat - s_p_sat0) / 64, (ovl_st_marks - s_p_mk0) / 64, (ovl_st_fast - s_p_fa0) / 64, (ovl_st_fine - s_p_fi0) / 64, ovl_fast ? "" : " nofast=1");
				s_p_sw0 = v1s_sw_tot; s_p_sc0 = v1s_sc_tot; s_p_sat0 = ovl_st_sat; s_p_mk0 = ovl_st_marks; s_p_fa0 = ovl_st_fast; s_p_fi0 = ovl_st_fine;
				s_p_mark = s_p_choose = s_p_guard = s_p_job = 0;
				s_p_mn = s_p_cn = s_p_gn = s_p_k = 0;
			}
		}
	}
	for (int _d = 0; _d < 6; _d++) sw_dfr[_d] = NULL;
}

static int gx2_nofence = -1;
static int fence_disabled(void)
{
	if (gx2_nofence == -1) {
		gx2_nofence = 0;
	}
	return gx2_nofence;
}

static int gx2_fencesync = -1;
static int fencesync(void)
{
	GT_GUARD();
	if (gx2_fencesync < 0) gx2_fencesync = 0;
	return gx2_fencesync;
}

void wiiu_gx2gpu_buf_endframe(void)
{
	GT_GUARD();
	if (gx2w_own_sel == gx2_bufsel && gx2_bufsel >= 0) return;
	if (g_state > 0 && !fence_disabled()) {
		wiiu_gx2_ctx_drain();
		GX2Flush();
		{ extern int gx2_frame_keeps_set(void);
		  if (gx2_frame_keeps_set()) return; }
		set_ts[gx2_bufsel] = GX2GetLastSubmittedTimeStamp();
		set_t[gx2_bufsel & 1] = OSGetSystemTime(); set_src[gx2_bufsel & 1] = 2;
		vs_ts[gx2_vsel % 3] = set_ts[gx2_bufsel];
		vs_st[gx2_vsel % 3] = vs_rg[gx2_vsel % 3];
		fw_call_t[gx2_bufsel & 1] = 0;
	}
}

static int s_bw_kept;
void wiiu_gx2gpu_buf_wait_kept(int k) { s_bw_kept = k; }
void wiiu_gx2gpu_buf_wait(void)
{
	GT_GUARD();
	if (s_bw_kept) { s_bw_kept = 0; return; }
	if (g_state > 0 && set_ts[gx2_bufsel]) {
		int fsv; if (gx2_on_cemu < 0)
			gx2_on_cemu = (OSGetCodegenCore() == 0);
		extern int wiiu_frame_count(void);
		if (wiiu_frame_count() <= 0)
			return;
		fsv = fencesync();
		OSTime _fw0 = OSGetSystemTime(); OSTime _fwc = gx2_dlts > 0 ? fw_call_t[gx2_bufsel & 1] : 0;
		OSTime tgt = (vsel3_live() && fsv != 1) ? vs_ts[gx2_vsel % 3] : set_ts[gx2_bufsel];
		if (GX2GetRetiredTimeStamp() < tgt) {
			if (fsv == 1)
				GX2DrawDone();
			else if (fsv == 2 || !gx2_on_cemu)
				GX2WaitTimeStamp(tgt);
		}
		if (_fwc && fw_n < 60) {
			fw_lead[fw_n] = (unsigned)wiiu_tb_us(_fw0 - _fwc);
			fw_wait[fw_n] = (unsigned)wiiu_tb_us(OSGetSystemTime() - _fw0);
			fw_npoll += fw_call_poll[gx2_bufsel & 1];
			if (++fw_n == 60) {
				qsort(fw_lead, 60, sizeof *fw_lead, fw_cmp);
				qsort(fw_wait, 60, sizeof *fw_wait, fw_cmp);
				SysPrintf("[dlfw] lead(call->wait) p50=%u p90=%u | wait p50=%u p90=%u us | from poll %u/60\n",
					  fw_lead[30], fw_lead[54], fw_wait[30], fw_wait[54], fw_npoll);
				fw_n = fw_npoll = 0;
			}
		}
		static int nwarn = 0;
		if (!gx2_on_cemu &&
		    GX2GetRetiredTimeStamp() < tgt &&
		    nwarn < 40) {
			nwarn++;
			SysPrintf("[fence] set %d still live after wait\n",
				gx2_bufsel);
		}
	}
}

void wiiu_gx2gpu_shutdown(void)
{
	wiiu_gx2gpu_winmem1_restore();
	if (g_state <= 0 || wiiu_os_quit) return;
	wiiu_gx2_ctx_drain();
	GX2Flush();
	{ uint32_t ts = GX2GetLastSubmittedTimeStamp();
	  unsigned long long t0 = wiiu_tb_now();
	  while (GX2GetRetiredTimeStamp() < ts &&
	         wiiu_tb_ms(wiiu_tb_now() - t0) < 2000)
		OSSleepTicks(1000); }
	g_state = -2;
}

void wiiu_gx2gpu_disarm(void)
{
	wiiu_gx2gpu_winmem1_restore();
	gx2w_prepared = 0;
	g_state = -2;
}

void wiiu_gx2gpu_reacquire(void)
{
	wiiu_gx2w_discard();
	gx2w_trace = 8;
	if (gx2w_cooldown < 3) gx2w_cooldown = 3;
	wcool_reacq = 1;
	g_reacq_n++;
	if (g_state > 0)
		gpu_free_shaders();
	if (o_fb_m1_lost) {
		memset(&o_fbt, 0, sizeof o_fbt);
		memset(&o_fb, 0, sizeof o_fb);
		o_fb_m1 = NULL;
		o_fb_m1_lost = 0;
		o_fb_reseed = !o_fb_restore;
	}
	vram_prev_valid = 0;
	dr_sync_state_reset();
	o_fb_need_sync = 1;
	if (g_state > 0 || g_state == -1)
		g_state = 0;
}

int wiiu_shot_verified; int wiiu_gx2gpu_shot_frame(const char *path, int sx, int sy, int w, int h) { return 0; }

static void vec_cold_surf(GX2Surface *sf)
{
	GT_GUARD();
	if (!sf || !sf->image) return;
	if (gx2_awr > 0 && (sf == &o_vovr.surface || sf == &o_mask.surface)) awr_note(__LINE__, AWR_W, 4, 0);
	if (sf == &o_vovr.surface) v1s_zero();
	memset(sf->image, 0, sf->imageSize);
	DCFlushRange(sf->image, sf->imageSize);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
		    sf->image, sf->imageSize);
}
static void vec_seed_gvram(void)
{
	GT_GUARD();
	extern unsigned short *psxVuw;
	int t, y;
	for (t = 0; t < 2; t++) {
		GX2Surface *sf = &g_vram[t].surface;
		uint8_t *im;
		uint32_t sp;
		if (!sf->image) continue;
		memset(sf->image, 0, sf->imageSize);
		im = (uint8_t *)sf->image;
		sp = sf->pitch;
		for (y = 0; y < VRAM_H; y++)
			memcpy(im + (size_t)y * sp * 2, psxVuw + y * VRAM_W,
			       (size_t)VRAM_W * 2);
		DCFlushRange(sf->image, sf->imageSize);
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			    sf->image, sf->imageSize);
	}
}

int gx2_opdone_diag;
void gx2_opdone_hit(const char *fn)
{
	static const char *last; static unsigned rep;
	static int busy;
	if (busy) return;
	busy = 1;
	GX2DrawDone();
	(void)last; (void)rep;
	SysPrintf("[opd] %s\n", fn);
	busy = 0;
	last = fn; rep = 0;
}

void gx2_opdone_draw(int line, int n)
{
	if (GX2GetDisplayListWriteStatus()) return;
	SysPrintf("[opd] draw L%d n=%d issued\n", line, n);
	GX2DrawDone();
	SysPrintf("[opd] draw L%d retired\n", line);
}

void wiiu_g4p_pre(void)
{
	if (gx2_dlts <= 0) return;
	unsigned k = swp_k & 7;
	swp_g[k][0] = swp_g[k][1] = 0;
	DCFlushRange(swp_g[k], 16);
	GX2SampleBottomGPUCycle(&swp_g[k][0]);
}
void wiiu_g4p_post(unsigned cpu_us)
{
	if (gx2_dlts <= 0) return;
	unsigned k = swp_k & 7;
	GX2SampleBottomGPUCycle(&swp_g[k][1]);
	uint32_t sc = 0, fc = 0; OSTime lf, lv;
	GX2GetSwapStatus(&sc, &fc, &lf, &lv);
	unsigned r = (swp_k + 4) & 7;
	DCInvalidateRange(swp_g[r], 16);
	if (swp_g[r][0] && swp_g[r][1] >= swp_g[r][0] && swp_n < 60) {
		swp_gpu[swp_n] = (unsigned)wiiu_tb_us(swp_g[r][1] - swp_g[r][0]);
		swp_cpu[swp_n] = cpu_us;
		swp_pend[swp_n] = sc - fc;
		swp_n++;
	}
	swp_k++;
	if (swp_n >= 60) {
		qsort(swp_gpu, 60, sizeof *swp_gpu, u_cmp);
		qsort(swp_cpu, 60, sizeof *swp_cpu, u_cmp);
		qsort(swp_pend, 60, sizeof *swp_pend, u_cmp);
		unsigned sn = setw_n;
		if (sn) { qsort(setw_wait, sn, sizeof *setw_wait, u_cmp); qsort(setw_age, sn, sizeof *setw_age, u_cmp); }
		SysPrintf("[swp] ival=%u pend p50=%u max=%u | present gpu p50=%u p90=%u cpu p50=%u us"
			  " | setw n=%u wait p50=%u p90=%u age p50=%u us drain=%u\n",
			  GX2GetSwapInterval(), swp_pend[30], swp_pend[59],
			  swp_gpu[30], swp_gpu[54], swp_cpu[30],
			  sn, sn ? setw_wait[sn / 2] : 0, sn ? setw_wait[sn * 9 / 10] : 0,
			  sn ? setw_age[sn / 2] : 0, setw_drain);
		swp_n = 0; setw_n = 0; setw_drain = 0;
	}
}
