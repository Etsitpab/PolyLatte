/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <string.h>
#include "wiiu_paths.h"
#include <dmae/mem.h>
#include <dmae/sync.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <dirent.h>
#include "wiiu_ctr.h"
#include "wiiu_cfg.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_system.h>
#include <coreinit/time.h>
#include <coreinit/cache.h>
#include <gx2/surface.h>
#include "wiiu_freeze_site.h"
#include <gx2/texture.h>
#include <gx2/draw.h>
#include <gx2/event.h>
#include <gx2/display.h>
#include <gx2/context.h>
#include <gx2/debug.h>
#include <avm/tv.h>
#include <sysapp/launch.h>
#include <proc_ui/procui.h>
#include "../../gpulib/plugin_lib.h"
#include "../../gpulib/gpu.h"
#include "../../SoftGPU/draw.h"
#include "../../SoftGPU/drawGX2.h"
#include "wiiu_osdframe.h"
#define OSDF_X 16
#define OSDF_Y 16
#define OSDF_CELL 16

struct rearmed_cbs pl_rearmed_cbs;

extern unsigned int hSyncCount;
extern unsigned int frame_counter;
extern void gpu_state_change(int what, int cycles);
extern int SysPrintf(const char *fmt, ...);

SDL_Window *wiiu_sdl_win = NULL;
SDL_Renderer *wiiu_sdl_rend = NULL;

volatile int wiiu_os_quit = 0;
volatile int wiiu_backgrounded = 0;
volatile unsigned wiiu_fg_reacq_n = 0;
volatile int wiiu_exit_menu_req = 0;
int wiiu_cb_mut = 0;

int wiiu_scanout_squelch = 0;
int wiiu_scr = 0;

volatile uint32_t wiiu_gx2ev_flip, wiiu_gx2ev_ovr, wiiu_gx2ev_vsync,
		  wiiu_gx2ev_drc;
volatile uint32_t wiiu_gx2ev_drcinfo;

void wiiu_gx2_event_cb(GX2EventType type, void *ud) {
	(void)type;
	switch ((uintptr_t)ud) {
	case 0: wiiu_gx2ev_flip++; break;
	case 1: wiiu_gx2ev_ovr++; break;
	case 2: wiiu_gx2ev_vsync++; break;
	}
}

static void wiiu_drc_conn_cb(uint32_t slot, BOOL attached) {
	wiiu_gx2ev_drc++;
	wiiu_gx2ev_drcinfo = (slot << 8) | (attached ? 1 : 0);
}
static int s_exit_pending = 0;
static OSTime s_exit_t0 = 0;
int wiiu_exit_pending(void) { return s_exit_pending; }

static void wiiu_foreground_reacquire(void);

static int s_pump_verbose = 0;
static int s_pump_safe = 0;
volatile unsigned wiiu_flip_stage = 0;
static int s_fr_marks = 0;
static int s_rehash_due = 0;
volatile int wiiu_rh_stage = 0;
volatile unsigned wiiu_gx2_last_sw = 0;
volatile unsigned wiiu_gx2_last_fl = 0;
volatile unsigned long long wiiu_fg_flush_deadline = 0;
volatile unsigned int wiiu_quit_stage = 0;
volatile unsigned int wiiu_pump_last_us = 0;
volatile unsigned int wiiu_pump_max_us = 0;
extern unsigned long long wiiu_tb_now(void);
extern unsigned long long wiiu_tb_us(unsigned long long dt);

volatile int wiiu_launch_issued = 0;

volatile int wiiu_sysmenu_req = 0;

int wiiu_quit_poll(void) {
	SDL_Event e;
	int quit = 0;
	wiiu_quit_stage = 1;
	if (wiiu_os_quit) { wiiu_quit_stage = 0; return 1; }
	{   static OSTime s_pq_prev;
	    static int s_pq_posts;
	    OSTime _pn = OSGetSystemTime();
	    if (s_pq_prev) {
	        unsigned _pg =
		    (unsigned)OSTicksToMilliseconds(_pn - s_pq_prev);
	        if (_pg > 200 && s_pq_posts < 48) {
	            char _pb[64]; s_pq_posts++;
	            snprintf(_pb, sizeof _pb, "[pg] pump gap %ums\n", _pg);
	            extern void wiiu_log_write_safe(const char *);
	            wiiu_log_write_safe(_pb);
	        }
	    }
	    s_pq_prev = _pn; }
	if (wiiu_exit_menu_req) {
		wiiu_exit_menu_req = 0;
		s_exit_pending = 1;
		s_exit_t0 = OSGetSystemTime();
		SysPrintf("[exit] menu-req -> quit\n");
		{ extern void wiiu_log_send(const char *);
		  wiiu_log_send("[xr] req\n"); }
		{ extern void wiiu_mark(const char *);
		  wiiu_mark("exit"); }
		{ extern void wiiu_log_send(const char *);
		  wiiu_log_send("[xr] marked\n"); }
		{ extern void wiiu_log_close_for_exit(void);
		  wiiu_log_close_for_exit(); }
		{ extern volatile int wiiu_exiting;
		  extern void wiiu_gx2gpu_disarm(void);
		  wiiu_exiting = 1;
		  wiiu_gx2gpu_disarm(); }
		{ extern void wiiu_log_send(const char *);
		  wiiu_log_send("[xr] disarmed\n"); }
		{ extern volatile unsigned wiiu_wd_post_seq,
			  wiiu_wd_drain_seq;
		  OSTime _d0 = OSGetSystemTime();
		  while (wiiu_wd_drain_seq != wiiu_wd_post_seq &&
			 OSTicksToMilliseconds(OSGetSystemTime() - _d0) < 1500)
			OSSleepTicks(OSMillisecondsToTicks(50));
		  extern void wiiu_log_send(const char *);
		  wiiu_log_send(wiiu_wd_drain_seq == wiiu_wd_post_seq
				? "[xr] fsdrained\n" : "[xr] fsdrain-timeout\n"); }
		{
		  extern void wiiu_log_send(const char *);
		  char fm[64];
		  snprintf(fm, sizeof fm, "[xr] scan tv=%d drc=%d\n",
			   (int)GX2GetSystemTVScanMode(),
			   (int)GX2GetSystemDRCScanMode());
		  wiiu_log_send(fm); }
		quit = 1;
	}
	extern void wiiu_log_flush(void);
	for (; !quit && !wiiu_os_quit ;) {
		if (wiiu_backgrounded || s_pump_verbose > 0) {
			static OSTime s_pump_flush_due;
			OSTime now = OSGetSystemTime();
			if (now >= s_pump_flush_due) {
				s_pump_flush_due =
					now + OSMillisecondsToTicks(250);
				wiiu_log_flush();
			}
			if (s_pump_verbose > 0) s_pump_verbose--;
		}
		if (s_pump_safe > 0) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[pS]>\n"); }
		wiiu_quit_stage = 2;
		int _pr;
		{   unsigned long long _p0 = wiiu_tb_now();
		    _pr = SDL_PollEvent(&e);
		    unsigned _pus = (unsigned)wiiu_tb_us(wiiu_tb_now() - _p0);
		    wiiu_pump_last_us = _pus;
		    if (_pus > wiiu_pump_max_us) wiiu_pump_max_us = _pus;
		}
		if (s_pump_safe > 0) { s_pump_safe--; extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[pS]<\n"); }
		wiiu_quit_stage = 3;
		if (!_pr) break;
		if (wiiu_backgrounded || s_pump_verbose > 0) {
		}
		if (e.type == SDL_QUIT)
			quit = 1;
		else if (e.type == SDL_APP_WILLENTERBACKGROUND ||
			 e.type == SDL_APP_DIDENTERBACKGROUND) {
			if (!wiiu_backgrounded)
				SysPrintf("[procui] background (pending=%d)\n",
					s_exit_pending);
			{ extern void wiiu_log_write_safe(const char *);
			  wiiu_log_write_safe("[pb] bg event\n"); }
			wiiu_backgrounded = 1;
			s_pump_safe = 2;
			if (s_exit_pending)
				quit = 1;
		} else if (e.type == SDL_APP_WILLENTERFOREGROUND ||
			   e.type == SDL_APP_DIDENTERFOREGROUND) {
			if (wiiu_backgrounded) {
				wiiu_backgrounded = 0;
				{ extern unsigned wiiu_log_bg_dropped;
				  if (wiiu_log_bg_dropped) {
					  wiiu_log_bg_dropped = 0;
				  } }
				SysPrintf("[procui] foreground reacquired\n");
				wiiu_log_flush();
				wiiu_foreground_reacquire();
			}
			s_pump_verbose = 8;
			s_pump_safe = 2;
			wiiu_fg_flush_deadline =
				OSGetSystemTime() + OSSecondsToTicks(10);
		}
	}
	if (s_exit_pending && !wiiu_backgrounded && !quit &&
	    OSTicksToMilliseconds(OSGetSystemTime() - s_exit_t0) > 2000) {
		SysPrintf("[exit] launch timeout -> reclaim\n");
		quit = 1;
	}
	if (wiiu_backgrounded && ProcUIIsRunning() && ProcUIInShutdown())
		quit = 1;
	if (quit) { extern int stop; stop = 1; wiiu_os_quit = 1; }
	{ extern volatile unsigned int wiiu_fg_reacq_n;
	  static unsigned int px_last = ~0u;
	  if (px_last != wiiu_fg_reacq_n) { px_last = wiiu_fg_reacq_n;
		  extern void wiiu_log_write_safe(const char *);
		  wiiu_log_write_safe("[pX] pump exit\n"); } }
	wiiu_quit_stage = 0;
	return quit || wiiu_os_quit;
}

extern void *SDL_WiiUGetWindowColorBuffer(SDL_Renderer *rend);
extern void *SDL_WiiUGetTextureColorBuffer(SDL_Texture *tex);

static SDL_Texture *s_tex[2] = {NULL, NULL};
static SDL_Texture *s_hires = NULL;
static int s_hires_w = 0, s_hires_h = 0;
static int gx2_scale = -1;
static int gx2_noreplay = -1;
static int s_live_apply = -1;
static int s_gx2_flag = -1;
static OSTime s_gx2_flag_t;
static int s_tex_idx = 0;
static int tex_w = 0;
static int tex_h = 0;

void wiiu_winmem1_hint(void)
{
#ifdef SDL_HINT_WIIU_WINDOWTEX_MEM1
	extern int wiiu_cfg_has(const char *); extern void wiiu_gx2gpu_winmem1_by_sdl(void);
	extern int wiiu_wm1_hint_info;
	int cg = (int)OSGetCodegenCore(), off = 0, set = 0;
	if (cg != 0 && !off) {
		set = SDL_SetHint(SDL_HINT_WIIU_WINDOWTEX_MEM1, "1"); wiiu_gx2gpu_winmem1_by_sdl(); }
	wiiu_wm1_hint_info = 1000 + cg * 100 + off * 10 + (set ? 1 : 0);
#endif
}

static int sdl_vout_open(void) {
	if (!wiiu_sdl_win) {
		if (SDL_Init(SDL_INIT_VIDEO) < 0)
			return -1;

		SDL_DisplayMode dm;
		int win_w = 1280, win_h = 720;
		if (SDL_GetCurrentDisplayMode(0, &dm) == 0 &&
		    dm.w > 0 && dm.h > 0) {
			win_w = dm.w;
			win_h = dm.h;
		}
		uint32_t wflags = 0;
		SysPrintf("[vout] window %dx%d (display0 %s) tvsc=%d drcsc=%d wfl=%x\n",
			win_w, win_h, dm.w > 0 ? "queried" : "fallback",
			(int)GX2GetSystemTVScanMode(), (int)GX2GetSystemDRCScanMode(),
			wflags);
		{
		  AVMTvResolution res = (AVMTvResolution)-1;
		  BOOL aok = AVMGetTVScanMode(&res);
		  char vm[96];
		  snprintf(vm, sizeof vm, "[scan] boot tv=%d drc=%d avm=%d/%d wfl=%x\n",
			   (int)GX2GetSystemTVScanMode(),
			   (int)GX2GetSystemDRCScanMode(), (int)aok, (int)res,
			   wflags);
		  extern void wiiu_log_send(const char *);
		  wiiu_log_send(vm); }
		wiiu_sdl_win = SDL_CreateWindow("PolyLatte",
			SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
			win_w, win_h, wflags);
		if (!wiiu_sdl_win)
			return -1;

		wiiu_winmem1_hint();
		wiiu_sdl_rend = SDL_CreateRenderer(wiiu_sdl_win, -1, 0);
		if (!wiiu_sdl_rend)
			return -1;
	}
	return 0;
}

static int wiiu_disp_w(int h) { return (h * 4 + 1) / 3; }

static void sdl_vout_set_mode(int w, int h, int raw_w, int raw_h, int bpp) {
	(void)raw_w;
	(void)raw_h;
	(void)bpp;

	if (s_tex[0] && (tex_w != w || tex_h != h)) {
		SDL_DestroyTexture(s_tex[0]);
		SDL_DestroyTexture(s_tex[1]);
		s_tex[0] = s_tex[1] = NULL;
		tex_w = 0;
		tex_h = 0;
	}

	if (!s_tex[0] && w > 0 && h > 0) {
		extern void wiiu_log_write_safe(const char *);
		wiiu_log_write_safe("[tm0] setmode tex0\n");
		s_tex[0] = SDL_CreateTexture(wiiu_sdl_rend, SDL_PIXELFORMAT_RGBA8888,
			SDL_TEXTUREACCESS_STREAMING, w, h);
		wiiu_log_write_safe("[tm1] setmode tex1\n");
		s_tex[1] = SDL_CreateTexture(wiiu_sdl_rend, SDL_PIXELFORMAT_RGBA8888,
			SDL_TEXTUREACCESS_STREAMING, w, h);
		wiiu_log_write_safe("[tm2] setmode done\n");
		if (s_tex[0] && s_tex[1]) {
			tex_w = w;
			tex_h = h;
			SDL_RenderSetLogicalSize(wiiu_sdl_rend, wiiu_disp_w(h), h);
		} else {
			static int s_tc_n;
			if (s_tc_n < 8)
				SysPrintf("[blk] tex create %dx%d failed: %s\n",
					w, h, SDL_GetError());
			s_tc_n++;
			if (s_tex[0]) SDL_DestroyTexture(s_tex[0]);
			if (s_tex[1]) SDL_DestroyTexture(s_tex[1]);
			s_tex[0] = s_tex[1] = NULL;
		}
	}
}

static int s_frame_count = 0;
static int s_fps_value = 0;
int wiiu_fps_value(void) { return s_fps_value; }
static int s_rt_value = -1;
int wiiu_rt_value(void) { return s_rt_value; }
void wiiu_rt_set(int v) { s_rt_value = v; }
static int s_gfps_value = -1;
int wiiu_gfps_value(void) { return s_gfps_value; }

int wiiu_frame_count(void) { return s_frame_count; }

static void wiiu_rh_drawdone(void) {
	extern volatile int wiiu_exiting;
	extern void wiiu_log_write_safe(const char *);
	if (wiiu_exiting || wiiu_os_quit)
		return;
	GX2Flush();
	uint32_t _ts = GX2GetLastSubmittedTimeStamp();
	OSTime _t0 = OSGetSystemTime();
	while (GX2GetRetiredTimeStamp() < _ts) {
		if (OSTicksToMilliseconds(OSGetSystemTime() - _t0) > 2000) {
			wiiu_log_write_safe("[sr!] rh drain timeout\n");
			return;
		}
		OSSleepTicks(OSMicrosecondsToTicks(200));
	}
	GX2DrawDone();
}

static void wiiu_scanout_rehash(void) {
	void *tv = NULL, *drc = NULL;
	uint32_t tvz = 0, drcz = 0;
	extern volatile int wiiu_exiting;
	extern int SDL_WiiUGetScanBuffers(SDL_Renderer *,
		void **, uint32_t *, void **, uint32_t *);
	if (wiiu_exiting || wiiu_os_quit)
		return;
	if (!wiiu_sdl_rend ||
	    SDL_WiiUGetScanBuffers(wiiu_sdl_rend, &tv, &tvz, &drc, &drcz))
		return;
	GX2DrcRenderMode dmode = GX2GetSystemDRCScanMode();
	GX2TVRenderMode tmode;
	switch (GX2GetSystemTVScanMode()) {
	case GX2_TV_SCAN_MODE_480I:
	case GX2_TV_SCAN_MODE_480P:
		tmode = GX2_TV_RENDER_MODE_WIDE_480P; break;
	case GX2_TV_SCAN_MODE_1080I:
	case GX2_TV_SCAN_MODE_1080P:
		tmode = GX2_TV_RENDER_MODE_WIDE_1080P; break;
	default:
		tmode = GX2_TV_RENDER_MODE_WIDE_720P; break;
	}
	extern void wiiu_log_write_safe(const char *);
	if (drc) {
		wiiu_rh_stage = 1;
		wiiu_log_write_safe("[sr1] drc dis\n");
		GX2SetDRCEnable(FALSE);
		wiiu_rh_stage = 2;
		wiiu_log_write_safe("[sr2] drc drain\n");
		wiiu_rh_drawdone();
		wiiu_rh_stage = 3;
		wiiu_log_write_safe("[sr3] drc null\n");
		GX2SetDRCBuffer(NULL, 0, GX2_DRC_RENDER_MODE_DISABLED,
			GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8,
			GX2_BUFFERING_MODE_SINGLE);
		wiiu_rh_stage = 4;
		wiiu_log_write_safe("[sr4] drc drain2\n");
		wiiu_rh_drawdone();
		wiiu_rh_stage = 5;
		wiiu_log_write_safe("[sr5] drc set\n");
		GX2SetDRCBuffer(drc, drcz, dmode,
			GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8,
			GX2_BUFFERING_MODE_DOUBLE);
		wiiu_rh_stage = 6;
		wiiu_log_write_safe("[sr6] drc en\n");
		GX2SetDRCEnable(TRUE);
	}
	if (tv) {
		wiiu_rh_stage = 7;
		wiiu_log_write_safe("[sr7] tv dis\n");
		GX2SetTVEnable(FALSE);
		wiiu_rh_stage = 8;
		wiiu_rh_drawdone();
		wiiu_rh_stage = 9;
		GX2SetTVBuffer(NULL, 0, tmode,
			GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8,
			GX2_BUFFERING_MODE_SINGLE);
		wiiu_rh_stage = 10;
		wiiu_rh_drawdone();
		wiiu_rh_stage = 11;
		GX2SetTVBuffer(tv, tvz, tmode,
			GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8,
			GX2_BUFFERING_MODE_DOUBLE);
		wiiu_rh_stage = 12;
		GX2SetTVEnable(TRUE);
		wiiu_rh_stage = 0;
		wiiu_log_write_safe("[sr8] tv done\n");
	}
	{
		GX2ColorBuffer *wcb = (GX2ColorBuffer *)
			SDL_WiiUGetWindowColorBuffer(wiiu_sdl_rend);
		uint32_t tw = wcb ? wcb->surface.width : 1920;
		uint32_t th = wcb ? wcb->surface.height : 1080;
		GX2SetTVScale(tw, th);
		GX2SetDRCScale(854, 480);
	}
	wiiu_rh_drawdone();
}

void wiiu_display_repair(void) {
	if (!wiiu_backgrounded)
		wiiu_scanout_rehash();
}

static void wiiu_foreground_reacquire(void) {
	extern void wiiu_gx2spike_reacquire(void);
	wiiu_fg_reacq_n++;
	extern void wiiu_gx2gpu_reacquire(void);
	extern void wiiu_log_flush(void);
	SDL_Texture *old_tex0 = s_tex[0], *old_tex1 = s_tex[1];
	SDL_Texture *old_hires = s_hires;
	s_tex[0] = s_tex[1] = NULL;
	tex_w = tex_h = 0;
	s_hires = NULL; s_hires_w = s_hires_h = 0;
	extern void wiiu_log_write_safe(const char *);
	SysPrintf("[procui] reacq: spike\n"); wiiu_log_flush();
	wiiu_log_write_safe("[rq0]\n");
	wiiu_gx2spike_reacquire();
	SysPrintf("[procui] reacq: gpu\n"); wiiu_log_flush();
	wiiu_log_write_safe("[rq1]\n");
	wiiu_gx2gpu_reacquire();
	SysPrintf("[procui] reacquired foreground\n");
	wiiu_log_flush();
	wiiu_log_write_safe("[rq2]\n");
	if (wiiu_sdl_rend) {
		SDL_SetRenderDrawColor(wiiu_sdl_rend, 0, 0, 0, 255);
		SDL_RenderClear(wiiu_sdl_rend);
		SDL_RenderPresent(wiiu_sdl_rend);
		SysPrintf("[procui] reacq: present\n");
		wiiu_log_flush();
	}
	if (wiiu_sdl_rend && (old_tex0 || old_tex1 || old_hires)) {
		unsigned u0 = (unsigned)(mallinfo().uordblks >> 10);
		if (old_tex0) SDL_DestroyTexture(old_tex0);
		if (old_tex1) SDL_DestroyTexture(old_tex1);
		if (old_hires) SDL_DestroyTexture(old_hires);
	}
	wiiu_log_write_safe("[rq3]\n");
	s_rehash_due = 3;
	wiiu_log_write_safe("[rq9]\n");
	s_fr_marks = 4;
}

extern unsigned long long wiiu_tb_now(void);
extern unsigned long long wiiu_tb_us(unsigned long long dt);
extern unsigned long long wiiu_tb_ms(unsigned long long dt);
extern unsigned long long wiiu_ms_ticks(unsigned long long ms);
unsigned long long wiiu_osticks_now(void) { return wiiu_tb_now(); }
unsigned long long wiiu_gx2replay_us = 0;
unsigned long long wiiu_replay_wall = 0;
unsigned long long wiiu_fence_wall = 0;

static SDL_BlendMode gx2_blendmode_for(int k)
{
	static SDL_BlendMode tab[5];
	static int built;
	if (!built) {
		tab[0] = SDL_BLENDMODE_NONE;
		tab[1] = SDL_BLENDMODE_BLEND;
		tab[2] = SDL_BLENDMODE_ADD;
		tab[3] = SDL_ComposeCustomBlendMode(
			SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE,
			SDL_BLENDOPERATION_REV_SUBTRACT,
			SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE,
			SDL_BLENDOPERATION_ADD);
		tab[4] = SDL_ComposeCustomBlendMode(
			SDL_BLENDFACTOR_SRC_ALPHA, SDL_BLENDFACTOR_ONE,
			SDL_BLENDOPERATION_ADD,
			SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE,
			SDL_BLENDOPERATION_ADD);
		built = 1;
	}
	return (k >= 0 && k < 5) ? tab[k] : SDL_BLENDMODE_NONE;
}

static int gx2_blend_chan(int d, int s, int k)
{
	switch (k) {
	case 1: d = (d + s) / 2; break;
	case 2: d += s; break;
	case 3: d -= s; break;
	case 4: d += s / 4; break;
	default: d = s;
	}
	return d < 0 ? 0 : d > 255 ? 255 : d;
}

static int gx2_sw_texel(const GX2Op *op, int tu, int tv, uint16_t *wout)
{
	extern unsigned char *psxVub;
	const uint16_t *vw = (const uint16_t *)psxVub;
	tv &= 255; tu &= 255;
	if (op->bpp == 2) {
		*wout = GETLE16(&vw[(op->page_off >> 1) + tv * 1024 + tu]);
		return 1;
	}
	uint8_t b = psxVub[op->page_off + tv * 2048 +
		(op->bpp == 0 ? (tu >> 1) : tu)];
	if (op->bpp == 0)
		b = (b >> ((tu & 1) << 2)) & 0xf;
	*wout = GETLE16(&vw[op->clutP + b]);
	return 1;
}

static void gx2_debug_composite(uint32_t *frame, int w, int h,
				int src_x, int src_y)
{
	const GX2Op *op = NULL;
	for (int t = 0; t < gx2_ni; t += 3) {
		for (int o = 0; o < gx2_nops; o++)
			if (t >= gx2_ops[o].iofs &&
			    t < gx2_ops[o].iofs + gx2_ops[o].icount)
				op = &gx2_ops[o];
		int i0 = gx2_idx[t], i1 = gx2_idx[t+1], i2 = gx2_idx[t+2];
		int ddx = op ? op->dx : 0, ddy = op ? op->dy : 0;
		float x0 = gx2_xy[i0*2] - ddx, y0 = gx2_xy[i0*2+1] - ddy;
		float x1 = gx2_xy[i1*2] - ddx, y1 = gx2_xy[i1*2+1] - ddy;
		float x2 = gx2_xy[i2*2] - ddx, y2 = gx2_xy[i2*2+1] - ddy;
		(void)src_x; (void)src_y;
		int minx = (int)fminf(x0, fminf(x1, x2)); if (minx < 0) minx = 0;
		int maxx = (int)fmaxf(x0, fmaxf(x1, x2)); if (maxx >= w) maxx = w-1;
		int miny = (int)fminf(y0, fminf(y1, y2)); if (miny < 0) miny = 0;
		int maxy = (int)fmaxf(y0, fmaxf(y1, y2)); if (maxy >= h) maxy = h-1;
		if (op && op->kind == 0) {
			if (maxx >= op->cw) maxx = op->cw - 1;
			if (maxy >= op->ch) maxy = op->ch - 1;
			if (minx > maxx || miny > maxy) continue;
		}
		float den = (y1-y2)*(x0-x2) + (x2-x1)*(y0-y2);
		if (den == 0.0f) continue;
		const GX2VertColor *c0 = &gx2_col[i0], *c1 = &gx2_col[i1],
		                   *c2 = &gx2_col[i2];
		for (int yy = miny; yy <= maxy; yy++)
			for (int xx = minx; xx <= maxx; xx++) {
				float w0 = ((y1-y2)*(xx-x2) + (x2-x1)*(yy-y2)) / den;
				float w1 = ((y2-y0)*(xx-x2) + (x0-x2)*(yy-y2)) / den;
				float w2 = 1.0f - w0 - w1;
				if (w0 < 0 || w1 < 0 || w2 < 0) continue;
				int r = (int)(w0*c0->r + w1*c1->r + w2*c2->r);
				int g = (int)(w0*c0->g + w1*c1->g + w2*c2->g);
				int b = (int)(w0*c0->b + w1*c1->b + w2*c2->b);
				if (op && op->tex) {
					int tu = (int)((w0*gx2_uv[i0*2] + w1*gx2_uv[i1*2] +
						w2*gx2_uv[i2*2]) * 256.0f);
					int tv = (int)((w0*gx2_uv[i0*2+1] + w1*gx2_uv[i1*2+1] +
						w2*gx2_uv[i2*2+1]) * 256.0f);
					uint16_t tp;
					gx2_sw_texel(op, tu, tv, &tp);
					if (!tp) continue;
					int tr = ((tp & 31) << 3) * r / 128;
					int tg = (((tp >> 5) & 31) << 3) * g / 128;
					int tb = (((tp >> 10) & 31) << 3) * b / 128;
					r = tr > 255 ? 255 : tr;
					g = tg > 255 ? 255 : tg;
					b = tb > 255 ? 255 : tb;
				}
				uint32_t *px = &frame[yy*w+xx];
				if (op && op->blend) {
					uint32_t d = *px;
					r = gx2_blend_chan((d>>16)&255, r, op->blend);
					g = gx2_blend_chan((d>>8)&255,  g, op->blend);
					b = gx2_blend_chan(d&255,       b, op->blend);
				}
				*px = 0xFF000000u | (r<<16) | (g<<8) | b;
			}
	}
}

static size_t wvid_fwrite_t(const void *d, size_t s, size_t n, FILE *f)
	{ size_t r; wiiu_freeze_site = FS_SITE_SHOT;
	  r = fwrite(d, s, n, f); wiiu_freeze_site = FS_SITE_NONE; return r; }
static int wvid_remove_t(const char *p)
	{ int r; wiiu_freeze_site = FS_SITE_SHOT;
	  r = remove(p); wiiu_freeze_site = FS_SITE_NONE; return r; }
#define fwrite(a,b,c,d) wvid_fwrite_t(a,b,c,d)
#define remove(a)       wvid_remove_t(a)
int wiiu_vec_sweep_active(void) { return 0; }
static OSTime s_present_next_ok = 0;
static int    s_present_gap_ms = 8;
static int    s_present_skip = 0;
static unsigned int s_present_dropped = 0;

unsigned long long wiiu_prof_present_us = 0;
unsigned long long wiiu_sdlq_us = 0;
unsigned long long wiiu_gxp_us = 0;
unsigned long long wiiu_osd_us = 0;
unsigned long long wiiu_flip_mtp_us = 0;
unsigned long long wiiu_flip_mtl_us = 0;
unsigned long long wiiu_flip_mtla_us = 0;
unsigned long long wiiu_flip_mtlb_us = 0;
unsigned long long wiiu_flip_mtaa_us = 0;
unsigned long long wiiu_flip_lad_us[12] = {0};
#define LADT(i) do { \
		wiiu_flip_lad_us[i] += wiiu_tb_us(wiiu_tb_now() - _vt4); \
	} while (0)
struct wiiu_prof_last_s {
	uint64_t gap, fl, emu, up, rep, pres, fen, sdlq, gxp, osd, vscan,
		mtp, mtl, mta, mtb, mtaa;
	int nops, drop, frame;
	unsigned flp;
} wiiu_prof_last;
static int      s_last_flip_dropped = 0;
int wiiu_gx2_live_enabled(void)
{
	if (s_live_apply < 0) {
		extern int wiiu_sd_has(const char *);
		s_live_apply = wiiu_cfg_has("gx2_nolive") ? 0 : 1;
	}
	return s_live_apply;
}

void wiiu_gx2_live_set(int on) { s_live_apply = !!on; }

void wiiu_gx2_live_renderer(int gx2_on)
{
	extern int gx2_r_enabled;
	extern int wiiu_gx2gpu_ready(void);
	{ extern void renderer_sync(void);
	  extern int wiiu_gx2w_pending(void);
	  extern void wiiu_gx2w_drain(void);
	  renderer_sync();
	  if (wiiu_gx2w_pending()) wiiu_gx2w_drain(); }
	if (gx2_on) {
		extern void wiiu_gx2gpu_state_restored(void);
		extern int wiiu_gx2gpu_fellback(void);
		if (wiiu_gx2gpu_fellback()) {
			SysPrintf("[gx2] live renderer -> gx2 REFUSED: GX2 init failed this session, software renderer until the next launch\n");
			gx2_r_enabled = 0; s_gx2_flag = 0; s_gx2_flag_t = wiiu_tb_now();
			return;
		}
		gx2_r_enabled = wiiu_gx2gpu_ready() ? 1 : 0;
		if (!gx2_r_enabled) { s_gx2_flag = 0; s_gx2_flag_t = wiiu_tb_now(); SysPrintf("[gx2] live renderer -> gx2 FAILED, staying on cpu\n"); return; }
		wiiu_gx2gpu_state_restored();
	} else {
		extern int wiiu_gx2gpu_export_vram(void);
		if (wiiu_gx2gpu_export_vram()) {
			SysPrintf("[gx2] vram exported -> cpu\n");
		}
		gx2_r_enabled = 0;
	}
	s_gx2_flag = gx2_on ? 1 : 0;
	s_gx2_flag_t = wiiu_tb_now();
	SysPrintf("[gx2] live renderer -> %s\n", gx2_on ? "gx2" : "cpu");
}

void wiiu_gx2_live_scale(int v)
{
	if (v < 1 || v > 4) return;
	gx2_scale = v;
	SysPrintf("[gx2] live scale x%d\n", v);
}

void wiiu_gx2_live_notex(int on)    { extern int gx2_notex_off; gx2_notex_off = !!on; } void wiiu_gx2_live_noreplay(int on) { gx2_noreplay = !!on; }

static void wiiu_bg_drop_pools(const char *why)
{
	extern int gx2_r_enabled, gx2_nv, gx2_ni, gx2_nops;
	extern int o_fb_need_sync;
	extern int wiiu_vec_sweep_active(void);
	extern void gx2_frame_reset(void);
	extern void wiiu_log_write_safe(const char *);
	static unsigned s_n, s_epoch[2] = { ~0u, ~0u };
	if (gx2_r_enabled <= 0 || (gx2_nops <= 0 && gx2_ni <= 0))
		return;
	if (wiiu_vec_sweep_active())
		return;
	int k = (why[0] == 'm');
	int first = (wiiu_fg_reacq_n != s_epoch[k]);
	s_epoch[k] = wiiu_fg_reacq_n;
	if (first || (s_n & 0x3f) == 0) {
		char b[112];
		snprintf(b, sizeof b, "[flip] %s drop: pools reset nv=%d ni=%d "
			 "ops=%d n=%u%s\n", why, gx2_nv, gx2_ni, gx2_nops,
			 s_n + 1, first ? " first" : "");
		wiiu_log_write_safe(b);
	}
	s_n++;
	o_fb_need_sync = 1;
	gx2_frame_reset();
}

static int s_noclr = -1;
static unsigned s_nc_skip, s_nc_clr, s_nc_rgeom, s_nc_rmenu, s_nc_rovl, s_nc_rfg, s_nc_rinit, s_nc_rfps, s_nc_frames;
static unsigned s_nc_rvec, s_nc_rper;
#define NOCLR_REFRESH 600
#define NOCLR_FRAMES 3
static unsigned s_nc_cpu;
static int s_lag_ok, s_lag_sx, s_lag_sy, s_lag_w, s_lag_h;
static int s_pres_lag, s_lp_sx, s_lp_sy, s_lp_w, s_lp_h;
static unsigned s_lag_n, s_lag_diff, s_lag_own, s_lag_cold;
static int s_lag_why;
static int s_lag_kill = -1;
static int s_lag_post;
static unsigned s_zlag_n;
static int s_post_pres;
static unsigned s_post_ep;
static void wklag_note(int owned, int sx, int sy, int w, int h)
{
	extern int wiiu_cfg_has(const char *);
	if (s_lag_kill < 0) s_lag_kill = 0;
	static unsigned s_lag_ep;
	s_pres_lag = 0;
	if (s_lag_ep != wiiu_fg_reacq_n) { s_lag_ep = wiiu_fg_reacq_n; s_lag_ok = 0; s_lag_why = 7; }
	if (owned) {
		s_lag_own++;
		if (!s_lag_ok) {
			s_lag_cold++;
			if (s_lag_cold <= 40)
				((void)0);
		}
		else if (!s_lag_kill) {
			s_pres_lag = 1;
			s_lp_sx = s_lag_sx; s_lp_sy = s_lag_sy;
			s_lp_w = s_lag_w; s_lp_h = s_lag_h;
			if (sx != s_lag_sx || sy != s_lag_sy || w != s_lag_w || h != s_lag_h)
				s_lag_diff++;
		}
	}
	s_lag_ok = 1;
	s_lag_sx = sx; s_lag_sy = sy; s_lag_w = w; s_lag_h = h;
	if ((++s_lag_n % 600) == 0)
		((void)0);
}
static int noclr_need_clear(int w, int h, int vec_scr)
{
	extern int wiiu_menu_active(void), wiiu_fps_enabled(void);
	extern int wiiu_gx2gpu_hires(void), wiiu_gx2gpu_vres(void), wiiu_gx2gpu_get_intpres(void);
	extern volatile unsigned wiiu_fg_reacq_n;
	static int s_spk;
	static unsigned long long s_key;
	static unsigned s_fg;
	static int s_left = NOCLR_FRAMES, s_ovl_left;
	static unsigned s_since;
	int why = 0;
	if (s_noclr < 0) {
		s_noclr = 1;
	}
	if (!s_noclr) return 1;
	GX2ColorBuffer *wcb = (GX2ColorBuffer *)SDL_WiiUGetWindowColorBuffer(wiiu_sdl_rend);
	unsigned long long key = 1469598103934665603ull;
#define NC_MIX(v) key = (key ^ (unsigned long long)(uintptr_t)(v)) * 1099511628211ull
	NC_MIX(w); NC_MIX(h); NC_MIX(wiiu_gx2gpu_hires()); NC_MIX(wiiu_gx2gpu_vres()); NC_MIX(wiiu_gx2gpu_get_intpres());
	NC_MIX(wcb); if (wcb) { NC_MIX(wcb->surface.width); NC_MIX(wcb->surface.height); NC_MIX(wcb->surface.image); }
	NC_MIX(s_hires); NC_MIX(s_nc_cpu);
#undef NC_MIX
	if (s_nc_frames++ < NOCLR_FRAMES) { why = 1; s_left = NOCLR_FRAMES; }
	if (key != s_key) { s_key = key; s_left = NOCLR_FRAMES; if (!why) why = 2; }
	if (wiiu_fg_reacq_n != s_fg || wiiu_backgrounded) { s_fg = wiiu_fg_reacq_n; s_left = NOCLR_FRAMES; why = 4; }
	int fps_force = wiiu_fps_enabled() && wiiu_gx2gpu_get_intpres();
	if (wiiu_menu_active() || s_spk) { s_ovl_left = NOCLR_FRAMES; why = 3; }
	else if (fps_force) { s_ovl_left = NOCLR_FRAMES; why = 5; }
	else if (vec_scr) { s_ovl_left = NOCLR_FRAMES; why = 6; }
	else if (s_ovl_left > 0) { s_ovl_left--; why = 3; }
	if (!why && s_left > 0) { s_left--; why = 2; }
	if (!why && ++s_since >= NOCLR_REFRESH) why = 7;
	if (why) {
		s_nc_clr++; s_since = 0;
		if (why == 1) s_nc_rinit++; else if (why == 2) s_nc_rgeom++; else if (why == 3) s_nc_rmenu++; else if (why == 5) s_nc_rfps++;
		else if (why == 6) s_nc_rvec++; else if (why == 7) s_nc_rper++; else s_nc_rfg++;
	} else s_nc_skip++;
	if ((s_nc_skip + s_nc_clr) % 600 == 0)
		((void)0);
	return why != 0;
}

static int s_repeat_present;

static void sdl_vout_flip_impl(const void *vram, int stride, int bgr24,
			      int x, int y, int w, int h, int dims_changed) {
	(void)x;
	(void)y;
	(void)dims_changed;

	if (!wiiu_sdl_rend)
		return;
	wiiu_flip_stage = 1; if (s_fr_marks) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[fR>]\n"); }

	OSTime _mtp0 = wiiu_tb_now();
	if (!wiiu_backgrounded && !wiiu_os_quit) {
	  extern GX2ContextState *wiiu_gx2gpu_ctx(void);
	  extern void wiiu_gx2_ctx_drain_reset(void);
	  GX2ContextState *ctx = wiiu_gx2gpu_ctx();
	  GX2SetContextState(ctx ? ctx : NULL);
	  wiiu_gx2_ctx_drain_reset(); }
	extern int wiiu_vec_sweep_active(void);
	const int vec_scr = wiiu_vec_sweep_active();
	if (!s_repeat_present) s_frame_count++;

	if (!s_repeat_present) {
		static int s_fps_n;
		static OSTime s_fps_t0;
		static unsigned s_fc0;
		s_fps_n++;
		OSTime ft = OSGetSystemTime();
		if (!s_fps_t0) { s_fps_t0 = ft; s_fc0 = frame_counter; }
		if (ft - s_fps_t0 >= OSMillisecondsToTicks(1000)) {
			unsigned long long dms =
				OSTicksToMilliseconds(ft - s_fps_t0) | 1;
			s_fps_value = (int)(s_fps_n * 1000 / dms);
			s_gfps_value = (int)((unsigned long long)
				(frame_counter - s_fc0) * 1000 / dms);
			s_fps_n = 0;
			s_fps_t0 = ft;
			s_fc0 = frame_counter;
		}
	}

	extern volatile unsigned wiiu_fg_reacq_n;
	unsigned reacq0 = wiiu_fg_reacq_n;
	wiiu_quit_poll();

	if (wiiu_fg_reacq_n != reacq0) {
		wiiu_flip_stage = 40;
		extern void wiiu_log_write_safe(const char *);
		wiiu_log_write_safe("[fB] midflip-reacq drop\n");
		wiiu_bg_drop_pools("midflip");
		s_lag_ok = 0; s_lag_why = 5; s_pres_lag = 0;
		return;
	}

	if (!wiiu_backgrounded && wiiu_sdl_rend) {
		extern int SDL_WiiUHasForeground(SDL_Renderer *);
		if (!SDL_WiiUHasForeground(wiiu_sdl_rend)) {
			wiiu_backgrounded = 1;
			SysPrintf("[flip] fg lost silently -> bg latch\n");
			{ extern void wiiu_log_write_safe(const char *);
			  wiiu_log_write_safe("[fL] silent fg loss\n"); }
		}
	}

	if (wiiu_os_quit || wiiu_backgrounded) {
		s_last_flip_dropped = 1;
		s_present_dropped++;
		static int s_r1;
		if ((s_r1++ & 0x3f) == 0)
			SysPrintf("[flip] r1-bg quit=%d bg=%d\n",
				wiiu_os_quit, wiiu_backgrounded);
		wiiu_flip_stage = 41;
		{   extern void wiiu_gx2w_drain(void);
		    wiiu_gx2w_drain(); }
		wiiu_bg_drop_pools("bg");
		s_lag_ok = 0; s_lag_why = 6; s_pres_lag = 0;
		wiiu_flip_stage = 42;
		return;
	}
	wiiu_flip_stage = 2;

	s_last_flip_dropped = 0;
	OSTime now = wiiu_tb_now();
	uint32_t sw_cnt = 0, fl_cnt = 0;
	{
		OSTime _lf, _lv;
		GX2GetSwapStatus(&sw_cnt, &fl_cnt, &_lf, &_lv);
		wiiu_gx2_last_sw = sw_cnt;
		wiiu_gx2_last_fl = fl_cnt;
	}
	wiiu_flip_stage = 3; if (s_fr_marks) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[f1] swapstat\n"); }
	int swap_busy = (int)(sw_cnt - fl_cnt) >= 2;
	static int s_nothrottle = -1;
	if (s_nothrottle < 0) {
		extern int wiiu_sd_has(const char *);
		s_nothrottle = 0;
	}
	if (!s_nothrottle &&
	    (now < s_present_next_ok || s_present_skip > 0 || swap_busy)) {
		if (s_present_skip > 0)
			s_present_skip--;
		s_present_dropped++;
		s_last_flip_dropped = 1;
		int gpu_dropped = 0;
		{
			extern int gx2_nops, gx2_r_enabled;
			extern unsigned short *psxVuw;
			extern int wiiu_gx2gpu_ready(void);
			extern int o_fb_need_sync;
			if (!s_present_skip && !swap_busy && !bgr24 && vram &&
			    w > 0 && h > 0 &&
			    gx2_r_enabled > 0 && gx2_nops > 0) {
				static int gx2_noreplay_d = -1;
				if (gx2_noreplay_d == -1) {
					extern int wiiu_sd_has(const char *);
					gx2_noreplay_d = wiiu_cfg_has("gx2_noreplay") ? 1 : 0;
				}
				extern int wiiu_vec_sweep_active(void);
				if (!gx2_noreplay_d && wiiu_gx2gpu_ready() &&
				    !wiiu_vec_sweep_active()) {
					extern void wiiu_gx2gpu_upload_vram_frame(
						const unsigned short *v,
						int sx, int sy, int w, int h);
					extern void wiiu_gx2gpu_replay_ops(
						int sx, int sy, int w, int h);
					extern int wiiu_gx2w_post(
						int sx, int sy, int w, int h,
						int noreplay);
					const uint16_t *base =
						(const uint16_t *)psxVuw;
					int ofs = (int)((const uint16_t *)vram - base);
					{ extern void wiiu_gx2gpu_scale_policy(int, int);
					  wiiu_gx2gpu_scale_policy(w, h); }
					int _own = wiiu_gx2w_post(ofs & 1023,
							ofs >> 10, w, h, 0);
					wklag_note(_own, ofs & 1023, ofs >> 10, w, h);
					s_lag_post = 0;
					s_pres_lag = 0;
					if (!_own) {
						wiiu_gx2gpu_upload_vram_frame(
							psxVuw, ofs & 1023,
							ofs >> 10, w, h);
						wiiu_gx2gpu_replay_ops(
							ofs & 1023,
							ofs >> 10, w, h);
					}
				}
			} else if (!bgr24 && vram && gx2_r_enabled > 0 &&
				   gx2_nops > 0) {
				o_fb_need_sync = 1;
				gpu_dropped = 1;
				s_lag_ok = 0; s_lag_why = 1;
			}
		}
		{
			extern void wiiu_gx2gpu_buf_endframe(void);
			extern void wiiu_gx2gpu_buf_wait(void);
			extern int wiiu_vec_sweep_active(void);
			OSTime _fw0 = wiiu_tb_now();
			if (!wiiu_vec_sweep_active()) {
				if (!gpu_dropped)
					wiiu_gx2gpu_buf_endframe();
				gx2_frame_reset();
				if (!gpu_dropped)
					wiiu_gx2gpu_buf_wait();
			}
			wiiu_fence_wall = wiiu_tb_us(
				wiiu_tb_now() - _fw0);
		}
		static int s_r2;
		if ((s_r2++ & 0x3f) == 0)
			((void)0);
		{   extern void wiiu_gx2w_commit(void);
		    wiiu_gx2w_commit(); }
		return;
	}

	wiiu_flip_stage = 4; if (s_fr_marks) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[f2] emit done\n"); }
	if (!s_tex[0] && w > 0 && h > 0)
		sdl_vout_set_mode(w, h, 0, 0, 0);
	wiiu_flip_stage = 5; if (s_fr_marks) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[fs] setmode\n"); }

	if (!s_tex[0] || w <= 0 || h <= 0 || vram == NULL) {
		wiiu_flip_stage = 50; if (s_fr_marks) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[fb] blank path\n"); }
		s_nc_cpu++;
		s_lag_ok = 0; s_lag_why = 3; s_pres_lag = 0;
		static int s_blk_n;
		if (s_blk_n < 8 || (s_blk_n & 0xff) == 0) {
		}
		s_blk_n++;
		SDL_SetRenderDrawColor(wiiu_sdl_rend, 0, 0, 0, 255);
		SDL_RenderClear(wiiu_sdl_rend);
		OSTime _p0 = wiiu_tb_now();
		SDL_RenderPresent(wiiu_sdl_rend);
		wiiu_prof_present_us += wiiu_tb_us(
			wiiu_tb_now() - _p0);
		unsigned pms = (unsigned)wiiu_tb_ms(wiiu_tb_now() - _p0);
		if (pms > 40) {
			if (s_present_gap_ms < 250) s_present_gap_ms *= 2;
			s_present_skip = pms > 2000 ? 60 : (int)(pms / 20);
			if (s_present_dropped > 50) {
				s_present_dropped = 0;
			}
		} else if (s_present_gap_ms > 8) {
			s_present_gap_ms -= 2;
		}
		s_present_next_ok = now + wiiu_ms_ticks(s_present_gap_ms);
		return;
	}

	int gpu_blit = 0;
	if (!bgr24 && vram && w > 0 && h > 0) {
		extern int wiiu_gx2gpu_ready(void);
		OSTime _ft = wiiu_tb_now();
		extern int wiiu_hbpoll_disabled(void);
		if (!wiiu_hbpoll_disabled() &&
		    (s_gx2_flag < 0 ||
		     _ft - s_gx2_flag_t > wiiu_ms_ticks(500))) {
			extern int wiiu_gx2_on(void);
			s_gx2_flag = wiiu_gx2_on() ? 1 : 0;
			s_gx2_flag_t = _ft;
		}
		extern int gx2_r_enabled, gx2_nops;
		if (s_gx2_flag && gx2_r_enabled > 0 && gx2_nops > 0 &&
		    !gx2_noreplay)
			gpu_blit = wiiu_gx2gpu_ready();
		else if (s_gx2_flag && gx2_r_enabled > 0 && gx2_nops == 0 &&
			 !gx2_noreplay) {
			static int kill = -1;
			static unsigned zn, zt;
			extern int wiiu_gx2gpu_seeded(void);
			extern int wiiu_cfg_has(const char *);
			if (kill < 0) kill = 0;
			zt++;
			if (!kill && wiiu_gx2gpu_seeded() && wiiu_gx2gpu_ready()) {
				gpu_blit = 1;
				zn++;
			}
			if ((zt & 0xff) == 1 || (zt % 600) == 0)
				((void)0);
		}
		wiiu_flip_stage = 6; if (s_fr_marks) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[fg] flag+ready\n"); }
	}

	SDL_Texture *tex = NULL;
	OSTime _vt0 = wiiu_tb_now(), _vt1 = _vt0, _vt2 = _vt0;
	static unsigned wiiu_conv_begin_us, wiiu_conv_lut_us, wiiu_conv_n;
	static unsigned wiiu_conv_rowcpy_us, wiiu_conv_pix_us;
	wiiu_flip_mtp_us += wiiu_tb_us(_vt0 - _mtp0);
	if (gpu_blit) {
		extern void wiiu_gx2gpu_upload_vram_frame(
			const unsigned short *v, int sx, int sy, int w, int h);
		extern unsigned short *psxVuw;
		int ofs = (int)((const uint16_t *)vram -
			(const uint16_t *)psxVuw);
		{   extern int wiiu_gx2w_post(int, int, int, int, int);
		    extern int wiiu_vec_sweep_active(void);
		    if (!wiiu_vec_sweep_active()) {
			extern void wiiu_gx2gpu_scale_policy(int, int);
			wiiu_gx2gpu_scale_policy(w, h);
		    }
		    s_pres_lag = 0;
		    extern int gx2_nops;
		    if (!wiiu_vec_sweep_active() && gx2_nops == 0) {
			extern void wiiu_gx2w_drain(void);
			extern int wiiu_gx2w_inflight(void);
			static int zlk = -1;
			if (zlk < 0) {
				extern int wiiu_cfg_has(const char *);
				zlk = 0;
			}
			extern int wiiu_gx2w_modeb(void);
			extern volatile unsigned wiiu_fg_reacq_n;
			if (!zlk && s_lag_post && s_post_pres && !s_lag_kill &&
			    s_post_ep == wiiu_fg_reacq_n && s_lag_ok &&
			    !wiiu_gx2w_modeb() && wiiu_gx2w_inflight()) {
				s_pres_lag = 1;
				s_lag_sx = ofs & 1023; s_lag_sy = ofs >> 10;
				s_lag_w = w; s_lag_h = h;
				s_lag_post = 0;
				if ((++s_zlag_n % 600) == 1)
					((void)0);
			} else {
				wiiu_gx2w_drain();
				wklag_note(0, ofs & 1023, ofs >> 10, w, h);
				s_lag_post = 0;
			}
		    } else if (!wiiu_vec_sweep_active()) {
			int _own = wiiu_gx2w_post(ofs & 1023, ofs >> 10, w, h, 0);
			wklag_note(_own, ofs & 1023, ofs >> 10, w, h);
			s_lag_post = _own; s_post_pres = s_pres_lag;
			{ extern volatile unsigned wiiu_fg_reacq_n; s_post_ep = wiiu_fg_reacq_n; }
			if (!_own)
				wiiu_gx2gpu_upload_vram_frame(
					(const unsigned short *)psxVuw,
					ofs & 1023, ofs >> 10, w, h);
		    } else { s_lag_ok = 0; s_lag_why = 4; } }
		wiiu_flip_stage = 7; if (s_fr_marks) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[fu] upload\n"); }
		_vt1 = wiiu_tb_now();
		if (noclr_need_clear(w, h, vec_scr)) {
		SDL_RenderClear(wiiu_sdl_rend);
		SDL_RenderFlush(wiiu_sdl_rend);
		} else {
			extern void *SDL_WiiUGetContextState(SDL_Renderer *);
			void *sc = SDL_WiiUGetContextState(wiiu_sdl_rend);
			if (sc) GX2SetContextState((GX2ContextState *)sc);
		}
		_vt2 = wiiu_tb_now();
		wiiu_sdlq_us += wiiu_tb_us(_vt2 - _vt1);
		wiiu_flip_stage = 8; if (s_fr_marks) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[f4] flush ok\n"); }
	} else {
		s_nc_cpu++;
		s_lag_ok = 0; s_pres_lag = 0;
		{ extern int gx2_nops; s_lag_why = gx2_nops ? 2 : 8; }
		uint8_t *dst = NULL;
		int pitch = 0;
		static uint32_t *stage;
		static int stage_sz;
		static int s_nogamegx2 = -1;
		if (s_nogamegx2 < 0) {
			extern int wiiu_sd_has(const char *);
			s_nogamegx2 = 0;
		}
		int direct = 0, direct16 = 0, pitch16 = 0;
		uint8_t *tex16 = NULL;
		{
			extern uint8_t *wiiu_gx2game_begin(SDL_Renderer *, int, int,
							   int *);
			extern uint8_t *wiiu_gx2game_begin16(SDL_Renderer *,
							     int, int, int *);
			GX2ColorBuffer *wcb0 =
				SDL_WiiUGetWindowColorBuffer(wiiu_sdl_rend);
			if (wcb0 && wcb0->surface.width && !s_nogamegx2 &&
			    !vec_scr) {
				static int s_u16ok = -1, s_u16_cnt = 0;
				if (--s_u16_cnt <= 0) {
					s_u16_cnt = 60;
					extern int wiiu_sd_has(const char *);
					s_u16ok = 1;
				}
				if (s_u16ok && !bgr24 && ((uintptr_t)vram & 3) == 0 &&
				    !(w & 1)) {
					tex16 = wiiu_gx2game_begin16(
						wiiu_sdl_rend, w, h, &pitch16);
					direct16 = tex16 != NULL;
				}
				if (!direct16) {
					uint8_t *td = wiiu_gx2game_begin(
						wiiu_sdl_rend, w, h, &pitch);
					direct = td != NULL;
				}
			}
		}
		OSTime _vtb = wiiu_tb_now();
		if (!direct16) {
		if ((int)(w * h * 4) > stage_sz) {
			free(stage);
			stage_sz = w * h * 4;
			stage = malloc(stage_sz);
		}
		if (!stage) {
			static int s_r4;
			if ((s_r4++ & 0x3f) == 0)
				((void)0);
			return;
		}
		dst = (uint8_t *)stage;
		pitch = w * 4;
		}

		const uint8_t *src = (const uint8_t *)vram;
		int src_pitch = stride * 2;

		static uint32_t lut_r[32], lut_g[32], lut_b[32];
		static int lut_ok;
		if (!lut_ok) {
			for (int i = 0; i < 32; i++) {
				lut_r[i] = (uint32_t)(i << 3) << 24;
				lut_g[i] = (uint32_t)(i << 3) << 16;
				lut_b[i] = (uint32_t)(i << 3) << 8;
			}
			lut_ok = 1;
		}
		static uint8_t rowbuf[1024 * 2];
		OSTime _vtc = wiiu_tb_now();
		wiiu_conv_begin_us += wiiu_tb_us(_vtb - _vt0);
		wiiu_conv_lut_us += wiiu_tb_us(_vtc - _vtb);
		OSTime _vtl0 = wiiu_tb_now();
		for (int row = 0; row < h && !direct16; row++) {
			const uint8_t *s = src + row * src_pitch;
			uint32_t *d32 = (uint32_t *)(dst + (size_t)row * pitch);
			if (bgr24) {
				for (int col = 0; col < w; col++, s += 3)
					d32[col] = ((uint32_t)s[0] << 24) |
						((uint32_t)s[1] << 16) |
						((uint32_t)s[2] << 8) | 0xFFu;
			} else {
				OSTime _r0 = wiiu_tb_now();
				memcpy(rowbuf, s, (size_t)w * 2);
				s = rowbuf;
				wiiu_conv_rowcpy_us += wiiu_tb_us(wiiu_tb_now() - _r0);
				int col = 0;
				for (; col + 1 < w; col += 2, s += 4) {
					uint32_t v = __builtin_bswap32(
						*(const uint32_t *)s);
					uint32_t p0 = v & 0xffff, p1 = v >> 16;
					d32[col] = lut_r[p0 & 31] |
						lut_g[(p0 >> 5) & 31] |
						lut_b[(p0 >> 10) & 31] | 0xFFu;
					d32[col + 1] = lut_r[p1 & 31] |
						lut_g[(p1 >> 5) & 31] |
						lut_b[(p1 >> 10) & 31] | 0xFFu;
				}
				if (col < w) {
					uint32_t p0 = GETLE16((const uint16_t *)s);
					d32[col] = lut_r[p0 & 31] |
						lut_g[(p0 >> 5) & 31] |
						lut_b[(p0 >> 10) & 31] | 0xFFu;
				}
			}
		}

		wiiu_conv_pix_us += wiiu_tb_us(wiiu_tb_now() - _vtl0);
		tex = s_tex[s_tex_idx];
		s_tex_idx ^= 1;
		_vt1 = wiiu_tb_now();
		{
			GX2ColorBuffer *wcb =
				SDL_WiiUGetWindowColorBuffer(wiiu_sdl_rend);
			int ow = wcb ? (int)wcb->surface.width : 0;
			int oh = wcb ? (int)wcb->surface.height : 0;
			int drew = 0;
			if (ow > 0 && oh > 0 && !s_nogamegx2 && !vec_scr) {
				int lw = wiiu_disp_w(h);
				int bw = (int)((int64_t)oh * lw / h), bh = oh;
				if (bw > ow) { bw = ow;
					bh = (int)((int64_t)ow * h / lw); }
				int dx = (ow - bw) / 2, dy = (oh - bh) / 2;
				extern int wiiu_gx2game_flip(SDL_Renderer *,
					const void *, int, int, int, int, int, int);
				SDL_RenderSetLogicalSize(wiiu_sdl_rend, 0, 0);
				SDL_RenderClear(wiiu_sdl_rend);
				SDL_RenderFlush(wiiu_sdl_rend);
				extern int wiiu_gx2game_draw(SDL_Renderer *, int, int,
					int, int, int, int);
				extern int wiiu_gx2game_draw16(SDL_Renderer *,
					int, int, int, int, int, int);
				extern void wiiu_gx2game_tex16inv(SDL_Renderer *);
				extern void *wiiu_gx2game_tex(SDL_Renderer *, int *,
					int *);
				void *tim = NULL;
				int tpitch = 0;
				if (direct16) {
					if (OSGetCodegenCore() != 0) {
						DCFlushRange((void *)src,
							(size_t)src_pitch * h);
						DMAETimeStamp ts = 0;
						int inflight = 0;
						size_t blk = (size_t)(h - 1) * src_pitch +
							(size_t)w * 2;
						if (pitch16 == src_pitch && (blk & 3) == 0) {
							ts = DMAECopyMem(tex16, src,
								(uint32_t)(blk / 4),
								DMAE_SWAP_NONE);
							DMAEWaitDone(ts);
						} else
						for (int r = 0; r < h; r++) {
							ts = DMAECopyMem(
								tex16 + r * pitch16,
								src + r * src_pitch,
								(uint32_t)w * 2 / 4,
								DMAE_SWAP_NONE);
							if (++inflight >= 32) {
								DMAEWaitDone(ts);
								inflight = 0;
							}
						}
						DMAEWaitDone(ts);
					} else {
						if (pitch16 == src_pitch)
							memcpy(tex16, src,
								(size_t)(h - 1) * src_pitch +
								(size_t)w * 2);
						else
						for (int r = 0; r < h; r++)
							memcpy(tex16 + r * pitch16,
								src + r * src_pitch,
								(size_t)w * 2);
					}
					wiiu_gx2game_tex16inv(wiiu_sdl_rend);
					drew = wiiu_gx2game_draw16(wiiu_sdl_rend,
						w, h, dx, dy, bw, bh);
				}
				if (!drew && direct)
					tim = wiiu_gx2game_tex(wiiu_sdl_rend,
						&tpitch, NULL);
				if (direct && tim) {
					if (OSGetCodegenCore() != 0) {
						DCFlushRange(stage,
							(size_t)pitch * h);
						DMAETimeStamp ts = 0;
						if (tpitch == pitch) {
							ts = DMAECopyMem(tim, stage,
								(uint32_t)pitch * h / 4,
								DMAE_SWAP_NONE);
						} else {
							uint8_t *d8 = tim;
							for (int r = 0; r < h; r++)
								ts = DMAECopyMem(
									d8 + r * tpitch,
									(uint8_t *)stage + r * pitch,
									(uint32_t)pitch / 4,
									DMAE_SWAP_NONE);
						}
						DMAEWaitDone(ts);
						extern void wiiu_gx2game_texinv(SDL_Renderer *);
						wiiu_gx2game_texinv(wiiu_sdl_rend);
					} else {
						uint8_t *d8 = tim;
						if (tpitch == pitch)
							memcpy(d8, stage,
								(size_t)pitch * h);
						else
							for (int r = 0; r < h; r++)
								memcpy(d8 + r * tpitch,
									(uint8_t *)stage + r * pitch,
									pitch);
						extern void wiiu_gx2game_texinv(SDL_Renderer *);
						wiiu_gx2game_texinv(wiiu_sdl_rend);
					}
					drew = wiiu_gx2game_draw(wiiu_sdl_rend, w, h,
						dx, dy, bw, bh);
				}
				if (!drew)
					drew = wiiu_gx2game_flip(wiiu_sdl_rend,
						stage, w, h, dx, dy, bw, bh);
				static int rlog;
				if (rlog < 3) {
					SysPrintf("[vgeo] rawblit=%d cbuf=%dx%d "
						"tex=%dx%d dr=%d,%d %dx%d\n",
						drew, ow, oh, w, h,
						dx, dy, bw, bh);
					rlog++;
				}
			}
			if (!drew && !vec_scr && stage) {
				uint8_t *tp; int tpitch;
				if (SDL_LockTexture(tex, NULL, (void **)&tp,
						    &tpitch) == 0) {
					if (tpitch == pitch)
						memcpy(tp, stage,
							(size_t)pitch * h);
					else
						for (int r = 0; r < h; r++)
							memcpy(tp + r * tpitch,
							       stage + r * pitch,
							       pitch);
					SDL_UnlockTexture(tex);
				}
				if (!(ow > 0 && oh > 0)) {
					SDL_RenderSetLogicalSize(
						wiiu_sdl_rend, 0, 0);
					SDL_RenderClear(wiiu_sdl_rend);
				}
				SDL_RenderCopy(wiiu_sdl_rend, tex, NULL,
					NULL);
			}
		}
		_vt2 = wiiu_tb_now();
		SDL_RenderSetLogicalSize(wiiu_sdl_rend, wiiu_disp_w(h), h);
	}
	wiiu_flip_stage = 9; if (s_fr_marks) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[f5] blit done\n"); }

	{
		extern int gx2_notex_off;
		if (gx2_r_enabled == -1) {
			extern int wiiu_sd_has(const char *);
			int gsrc = 0;
			extern int wiiu_gx2_on_ex(int *);
			gx2_r_enabled = wiiu_gx2_on_ex(&gsrc) ? 2 : 0;
			gx2_notex_off = wiiu_cfg_has("gx2_notex") ? 1 : 0;
			SysPrintf("[gx2] renderer %s\n",
				gx2_r_enabled ? "ENABLED (op-replay)" : "disabled");
			{ extern void wiiu_gx2_defaults_log(int, int);
			  wiiu_gx2_defaults_log(gx2_r_enabled > 0, gsrc); }
		}
		if (gx2_scale == -1) {
			gx2_scale = 1;
		}
		if (gx2_noreplay == -1) {
			extern int wiiu_sd_has(const char *);
			gx2_noreplay = wiiu_cfg_has("gx2_noreplay") ? 1 : 0;
			if (gx2_noreplay) SysPrintf("[gx2] replay DISABLED\n");
		}
		if (gx2_noreplay && gx2_nops > 0) {
		}
		if (gx2_r_enabled == 2) {
			extern char *wiiu_iso_name(void);
			if (wiiu_iso_name()[0]) {
				extern int wiiu_game_file_present(
					const char *name);
				gx2_r_enabled =
				    wiiu_game_file_present("gx2off") ? 0 : 1;
				SysPrintf("[gx2] iso='%s' opt-out=%s\n",
					wiiu_iso_name(),
					gx2_r_enabled ? "no" : "yes");
			}
		}
		if (gx2_r_enabled > 0 && gx2_nops > 0 && !gx2_noreplay && vram &&
		    !bgr24) {
			if (!gpu_blit) {
				extern void gx2_flush_uploads(void);
				gx2_flush_uploads();
			}
			extern unsigned short *psxVuw;
			const uint16_t *base = (const uint16_t *)psxVuw;
			int ofs = (int)((const uint16_t *)vram - base);
			int src_x = ofs & 1023, src_y = ofs >> 10;
			int sc = gpu_blit ? 1 : gx2_scale;
			SDL_Texture *canvas = NULL;
			if (sc > 1) {
				if (!s_hires || s_hires_w != w * sc ||
				    s_hires_h != h * sc) {
					if (s_hires) SDL_DestroyTexture(s_hires);
					s_hires = SDL_CreateTexture(wiiu_sdl_rend,
						SDL_PIXELFORMAT_RGBA8888,
						SDL_TEXTUREACCESS_TARGET,
						w * sc, h * sc);
					s_hires_w = s_hires ? w * sc : 0;
					s_hires_h = s_hires ? h * sc : 0;
				}
				if (s_hires) {
					canvas = s_hires;
					SDL_SetRenderTarget(wiiu_sdl_rend, canvas);
					if (!gpu_blit) {
						SDL_RenderCopy(wiiu_sdl_rend, tex,
							NULL, NULL);
					}
				} else sc = 1;
			}
			static int gx2_logf = 0;
			if (gx2_logf++ % 15 == 0) {
				extern int gx2_st_overflow;
				{ extern void gx2tw_print_line(const char *); gx2tw_print_line("live"); }
				{ extern unsigned long long wiiu_gx2replay_us;
				  wiiu_gx2replay_us = 0; }
				{ extern unsigned long long wiiu_gx2dr_cmp,
					wiiu_gx2dr_cpy, wiiu_gx2dr_pre,
					wiiu_gx2dr_tot, wiiu_gx2dr_scan,
					wiiu_gx2dr_hash, wiiu_gx2dr_mrg,
					wiiu_gx2dr_fr, wiiu_gx2dr_frkb,
					wiiu_gx2st_dmae, wiiu_gx2st_cpu,
					wiiu_gx2up_body_us, wiiu_gx2up_full_us,
					wiiu_gx2dr_mm;
				  wiiu_gx2dr_cmp = wiiu_gx2dr_cpy =
					wiiu_gx2dr_tot = wiiu_gx2dr_scan =
					wiiu_gx2dr_hash = wiiu_gx2dr_mrg =
					wiiu_gx2dr_fr = wiiu_gx2dr_frkb =
					wiiu_gx2st_dmae = wiiu_gx2st_cpu =
					wiiu_gx2dr_pre = wiiu_gx2up_body_us =
					wiiu_gx2up_full_us = wiiu_gx2dr_mm = 0; }
				{ extern void wiiu_drtight_print(void);
				  wiiu_drtight_print(); }
				{ extern unsigned long long gx2_cyc_lookup, gx2_cyc_expand,
				                         gx2_cyc_inval, gx2_cyc_dispatch;
				  gx2_cyc_lookup = gx2_cyc_expand = gx2_cyc_inval =
					gx2_cyc_dispatch = 0; }
				{ extern int gx2_dbg_offx, gx2_dbg_offy;
				  }
			}
			OSTime _ro0 = wiiu_tb_now();
			if (gpu_blit) {
				extern void wiiu_gx2gpu_replay_ops(
					int sx, int sy, int w, int h);
				extern void wiiu_gx2gpu_present(GX2ColorBuffer *cb,
					int sx, int sy, int w, int h, float disp_ar);
				{ extern void wiiu_gx2gpu_winmem1(void *);
				  wiiu_gx2gpu_winmem1(SDL_WiiUGetWindowColorBuffer(wiiu_sdl_rend)); }
				GX2ColorBuffer *ocb = canvas ?
					(GX2ColorBuffer *)SDL_WiiUGetTextureColorBuffer(canvas) :
					(GX2ColorBuffer *)SDL_WiiUGetWindowColorBuffer(wiiu_sdl_rend);
				{
					static int s_ocb;
					if ((s_ocb++ & 0x3f) == 0)
						((void)0);
				}
				if (ocb) {
					OSTime _rp0 = wiiu_tb_now();
					{   extern int wiiu_gx2w_own_cur(void);
					    extern int wiiu_vec_sweep_active(void);
					    if (!wiiu_gx2w_own_cur() &&
						!wiiu_vec_sweep_active())
						wiiu_gx2gpu_replay_ops(
							src_x, src_y, w, h); }
					wiiu_replay_wall = wiiu_tb_us(
						wiiu_tb_now() - _rp0);
					{   OSTime _xp0 = wiiu_tb_now();
					    if (s_pres_lag)
						wiiu_gx2gpu_present(ocb, s_lp_sx, s_lp_sy, s_lp_w, s_lp_h,
						    canvas ? (float)s_lp_w / s_lp_h : 4.0f / 3.0f);
					    else
						wiiu_gx2gpu_present(ocb, src_x, src_y, w, h,
						    canvas ? (float)w / h : 4.0f / 3.0f);
					    wiiu_gxp_us += wiiu_tb_us(
						wiiu_tb_now() - _xp0); }
				}
			} else {
			static float xfm_xy[GX2_MAX_VERTS * 2];
			static float xfm_uv[GX2_MAX_VERTS * 2];
			for (int o = 0; o < gx2_nops; o++) {
				const GX2Op *op = &gx2_ops[o];
				int ve = (o + 1 < gx2_nops) ? gx2_ops[o+1].v0
				                          : gx2_nv;
				float tu = op->tile >= 0 ?
					(float)(op->tile % 16) : 0.0f;
				float tv = op->tile >= 0 ?
					(float)(op->tile / 16) : 0.0f;
				for (int i = op->v0; i < ve; i++) {
					xfm_xy[i*2+0] = (gx2_xy[i*2+0] - op->dx) * sc;
					xfm_xy[i*2+1] = (gx2_xy[i*2+1] - op->dy) * sc;
					xfm_uv[i*2+0] = (gx2_uv[i*2+0] + tu) / 16.0f;
					xfm_uv[i*2+1] = (gx2_uv[i*2+1] + tv) / 12.0f;
				}
			}
			for (int o = 0; o < gx2_nops; o++) {
				const GX2Op *op = &gx2_ops[o];
				if (op->kind == 1) {
					SDL_Rect sr = { op->bx - src_x,
						op->by - src_y, op->bw, op->bh };
					SDL_Rect dr = { sr.x * sc, sr.y * sc,
						sr.w * sc, sr.h * sc };
					if (sr.x < 0) { dr.x = 0;
						dr.w += sr.x * sc;
						sr.w += sr.x; sr.x = 0; }
					if (sr.y < 0) { dr.y = 0;
						dr.h += sr.y * sc;
						sr.h += sr.y; sr.y = 0; }
					if (sr.x + sr.w > w) {
						sr.w = w - sr.x;
						dr.w = sr.w * sc; }
					if (sr.y + sr.h > h) {
						sr.h = h - sr.y;
						dr.h = sr.h * sc; }
					if (sr.w > 0 && sr.h > 0) {
						SDL_RenderSetClipRect(
							wiiu_sdl_rend, NULL);
						SDL_SetRenderDrawBlendMode(
							wiiu_sdl_rend,
							SDL_BLENDMODE_NONE);
						SDL_RenderCopy(wiiu_sdl_rend,
							tex, &sr, &dr);
					}
					continue;
				}
				int ic = op->icount, e = o + 1;
				while (e < gx2_nops &&
				       gx2_ops[e].kind == 0 &&
				       gx2_ops[e].tex == op->tex &&
				       gx2_ops[e].blend == op->blend &&
				       gx2_ops[e].cw == op->cw &&
				       gx2_ops[e].ch == op->ch)
					ic += gx2_ops[e++].icount;
				o = e - 1;
				SDL_Rect clip = { 0, 0, op->cw * sc, op->ch * sc };
				SDL_RenderSetClipRect(wiiu_sdl_rend, &clip);
				SDL_BlendMode bm = gx2_blendmode_for(op->blend);
				SDL_Texture *optex = (op->tex == GX2_RAW_TEX) ?
					NULL : (SDL_Texture *)op->tex;
				if (optex)
					SDL_SetTextureBlendMode(optex, bm);
				else
					SDL_SetRenderDrawBlendMode(
						wiiu_sdl_rend, bm);
				int vlo = op->v0;
				int vhi = (e < gx2_nops) ? gx2_ops[e].v0
				                         : gx2_nv;
				static uint16_t grp_idx[GX2_MAX_IDX];
				for (int i = 0; i < ic; i++)
					grp_idx[i] = gx2_idx[op->iofs + i] - vlo;
				SDL_RenderGeometryRaw(wiiu_sdl_rend,
					optex,
					xfm_xy + vlo * 2, 2 * (int)sizeof(float),
					(SDL_Color *)(gx2_col + vlo), sizeof(SDL_Color),
					xfm_uv + vlo * 2, 2 * (int)sizeof(float),
					vhi - vlo, grp_idx, ic,
					sizeof(uint16_t));
			}
			SDL_RenderSetClipRect(wiiu_sdl_rend, NULL);
			SDL_SetRenderDrawBlendMode(wiiu_sdl_rend, SDL_BLENDMODE_NONE);
			}
			wiiu_gx2replay_us += wiiu_tb_us(wiiu_tb_now() - _ro0);
			if (canvas) {
				SDL_SetRenderTarget(wiiu_sdl_rend, NULL);
				{
					GX2ColorBuffer *ccb = (GX2ColorBuffer *)
						SDL_WiiUGetTextureColorBuffer(canvas);
					if (ccb && ccb->surface.image)
						GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER,
							ccb->surface.image, ccb->surface.imageSize);
				}
				SDL_RenderCopy(wiiu_sdl_rend, canvas, NULL, NULL);
			}
		} else if (gpu_blit) {
			extern unsigned short *psxVuw;
			extern void wiiu_gx2gpu_present(GX2ColorBuffer *cb,
				int sx, int sy, int w, int h, float disp_ar);
			int ofs = (int)((const uint16_t *)vram -
				(const uint16_t *)psxVuw);
			{   OSTime _xp0 = wiiu_tb_now();
			    if (s_pres_lag)
				wiiu_gx2gpu_present(
				    (GX2ColorBuffer *)SDL_WiiUGetWindowColorBuffer(
					wiiu_sdl_rend),
				    s_lp_sx, s_lp_sy, s_lp_w, s_lp_h, 4.0f / 3.0f);
			    else
			    wiiu_gx2gpu_present(
				(GX2ColorBuffer *)SDL_WiiUGetWindowColorBuffer(
					wiiu_sdl_rend),
				ofs & 1023, ofs >> 10, w, h, 4.0f / 3.0f);
			    wiiu_gxp_us += wiiu_tb_us(wiiu_tb_now() - _xp0); }
		}
		{ extern int gx2_r_enabled;
		  extern unsigned int frame_counter;
		  extern void gx2_trace_live_flip(unsigned int);
		  if (gx2_r_enabled > 0) gx2_trace_live_flip(frame_counter); }
		{
			extern void wiiu_gx2gpu_buf_endframe(void);
			extern void wiiu_gx2gpu_buf_wait(void);
			extern int wiiu_vec_sweep_active(void);
			OSTime _fw0 = wiiu_tb_now();
			if (!wiiu_vec_sweep_active()) {
				{ extern int gx2_frame_keeps_set(void);
				  extern void wiiu_gx2gpu_buf_wait_kept(int);
				  wiiu_gx2gpu_buf_wait_kept(gx2_frame_keeps_set()); }
				wiiu_gx2gpu_buf_endframe();
				if (bgr24) { extern int o_fb_need_sync; o_fb_need_sync = 1; }
				gx2_frame_reset();
				wiiu_gx2gpu_buf_wait();
			}
			wiiu_fence_wall = wiiu_tb_us(
				wiiu_tb_now() - _fw0);
		}
	}
	wiiu_flip_stage = 10; if (s_fr_marks) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[f6] replay done\n"); }

	static int s_nogx2 = -1;
	if (s_nogx2 < 0) {
		extern int wiiu_sd_has(const char *);
		s_nogx2 = 0;
	}

	OSTime _osd0 = wiiu_tb_now();
	if (!s_nogx2) {
		extern void wiiu_gx2spike_flip(SDL_Renderer *rend);
		SDL_RenderFlush(wiiu_sdl_rend);
		wiiu_gx2spike_flip(wiiu_sdl_rend);
	}

	{
		extern int wiiu_menu_active(void);
		extern void wiiu_menu_composite_cbuf(GX2ColorBuffer *cb,
						     int dw, int dh);
		extern int wiiu_gx2menu_flip(SDL_Renderer *rend,
					     int dw, int dh);
		if (!s_nogx2 && wiiu_menu_active()) {
			if (!wiiu_gx2menu_flip(wiiu_sdl_rend,
					       wiiu_disp_w(h), h)) {
				GX2ColorBuffer *cb = (GX2ColorBuffer *)
					SDL_WiiUGetWindowColorBuffer(
						wiiu_sdl_rend);
				if (cb) {
					GX2DrawDone();
					wiiu_menu_composite_cbuf(
						cb, wiiu_disp_w(h), h);
				}
			}
		}
	}

	if (!s_nogx2) {
		extern int wiiu_fps_flip(SDL_Renderer *rend, int dw, int dh);
		wiiu_fps_flip(wiiu_sdl_rend, wiiu_disp_w(h), h);
	}

	{
		extern int wiiu_menu_active(void);
		static int probe_n;
		if (wiiu_menu_active() && probe_n < 40) {
			probe_n++;
			GX2ColorBuffer *cb = (GX2ColorBuffer *)
				SDL_WiiUGetWindowColorBuffer(wiiu_sdl_rend);
			if (cb && cb->surface.image) {
				GX2DrawDone();
				const GX2Surface *sf = &cb->surface;
				uintptr_t a = (uintptr_t)sf->image & ~(uintptr_t)31;
				DCInvalidateRange((void *)a,
					(uint32_t)(((uintptr_t)sf->image - a) +
					sf->imageSize + 31) & ~(uintptr_t)31);
				const uint32_t *im = (const uint32_t *)sf->image;
				uint32_t mid = im[(sf->height/2) * sf->pitch +
				                  sf->width/2];
				uint32_t cor = im[(sf->height/4) * sf->pitch +
				                  sf->width/4];
			}
		}
	}

	wiiu_osd_us += wiiu_tb_us(wiiu_tb_now() - _osd0);

	OSTime _vt3 = wiiu_tb_now();
	{ extern void wiiu_gx2menu_commit(SDL_Renderer *); wiiu_gx2menu_commit(wiiu_sdl_rend); }
	wiiu_flip_stage = 11; if (s_fr_marks) { extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[f3] pre-present\n"); }
	{ extern void wiiu_g4p_pre(void); wiiu_g4p_pre(); }
	SDL_RenderPresent(wiiu_sdl_rend);
	wiiu_flip_stage = 0; if (s_fr_marks) { s_fr_marks--; extern void wiiu_log_write_safe(const char *); wiiu_log_write_safe("[fR<]\n"); }
	if (wiiu_scanout_squelch == 2) wiiu_scanout_squelch = 0;
	OSTime _vt4 = wiiu_tb_now();
	{ extern void wiiu_g4p_post(unsigned); wiiu_g4p_post((unsigned)wiiu_tb_us(_vt4 - _vt3)); }
	{
		static int s_gx2ev;
		if (!s_gx2ev) {
			s_gx2ev = 1;
			extern void wiiu_gx2_event_cb(GX2EventType, void *);
			GX2SetEventCallback(GX2_EVENT_TYPE_FLIP,
				wiiu_gx2_event_cb, (void *)0);
			GX2SetEventCallback(GX2_EVENT_TYPE_DISPLAY_LIST_OVERRUN,
				wiiu_gx2_event_cb, (void *)1);
			GX2SetEventCallback(GX2_EVENT_TYPE_VSYNC,
				wiiu_gx2_event_cb, (void *)2);
			GX2SetDRCConnectCallback(0, wiiu_drc_conn_cb);
		}
		{
			extern volatile uint32_t wiiu_gx2ev_flip, wiiu_gx2ev_ovr,
				wiiu_gx2ev_vsync, wiiu_gx2ev_drc, wiiu_gx2ev_drcinfo;
			static uint32_t p_flip, p_ovr, p_vs, p_drc;
			if (wiiu_gx2ev_flip != p_flip || wiiu_gx2ev_ovr != p_ovr ||
			    wiiu_gx2ev_drc != p_drc) {
				p_flip = wiiu_gx2ev_flip; p_ovr = wiiu_gx2ev_ovr;
				p_vs = wiiu_gx2ev_vsync; p_drc = wiiu_gx2ev_drc;
			}
		}
		static int s_r9;
		if (s_r9 < 32 || (s_r9 & 0x3f) == 0) {
			uint32_t sw2, fl2; OSTime lft, lvt;
			GX2GetSwapStatus(&sw2, &fl2, &lft, &lvt);
			static int s_tvm;
			if (!s_tvm) {
				s_tvm = 1;
				GX2ColorBuffer *wcb = (GX2ColorBuffer *)
					SDL_WiiUGetWindowColorBuffer(wiiu_sdl_rend);
				SysPrintf("[flip] tvmode=%d wcb=%dx%d\n",
					(int)GX2GetSystemTVScanMode(),
					wcb ? (int)wcb->surface.width : -1,
					wcb ? (int)wcb->surface.height : -1);
			}
			{ extern void GX2GetCurrentScanBuffer(GX2ScanTarget,
					GX2ColorBuffer *);
			  static GX2ColorBuffer _cs;
			  static uintptr_t _cbase, _chalf;
			  memset(&_cs, 0, sizeof _cs);
			  GX2GetCurrentScanBuffer(GX2_SCAN_TARGET_TV, &_cs);
			  uintptr_t ci = (uintptr_t)_cs.surface.image;
			  if (!_cbase || ci < _cbase) _cbase = ci;
			  else if (ci != _cbase && !_chalf) _chalf = ci;
			  }
		}
		s_r9++;
	}

	{
		extern int wiiu_cb_mut;
		static GX2ColorBuffer s_cb_base;
		static GX2ColorBuffer *s_cb_ptr;
		GX2ColorBuffer *wcb = (GX2ColorBuffer *)
			SDL_WiiUGetWindowColorBuffer(wiiu_sdl_rend);
		if (wcb) {
			if (wcb != s_cb_ptr) {
				s_cb_ptr = wcb;
				s_cb_base = *wcb;
				wiiu_cb_mut = 0;
			} else if (memcmp(wcb, &s_cb_base,
					sizeof(GX2ColorBuffer))) {
				const uint8_t *a = (const uint8_t *)wcb;
				const uint8_t *b = (const uint8_t *)&s_cb_base;
				int f = -1, l = -1;
				for (size_t i = 0; i < sizeof(GX2ColorBuffer); i++)
					if (a[i] != b[i]) { if (f < 0) f = i; l = i; }
				s_cb_base = *wcb;
				wiiu_cb_mut++;
			}
		}
	}

	wiiu_flip_mtaa_us += wiiu_tb_us(wiiu_tb_now() - _vt4);

	LADT(0);

	LADT(1);

	LADT(2);

	LADT(3);
	LADT(4);

	LADT(5);

	{
		static int boot_rehash;
		if (!boot_rehash && wiiu_frame_count() >= 90) {
			boot_rehash = 1;
			wiiu_scanout_rehash();
		}
	}
	LADT(6);

	{
		static OSTime s_scal_t0;
		OSTime t = wiiu_tb_now();
		if (!s_scal_t0) s_scal_t0 = t;
		if (wiiu_tb_us(t - s_scal_t0) >= 1000000) {
			s_scal_t0 = t;
			GX2ColorBuffer *wcb = (GX2ColorBuffer *)
				SDL_WiiUGetWindowColorBuffer(wiiu_sdl_rend);
			uint32_t tw = wcb ? wcb->surface.width : 1920;
			uint32_t th = wcb ? wcb->surface.height : 1080;
			GX2SetTVScale(tw, th);
			GX2SetDRCScale(854, 480);
		}
	}
	LADT(8);
	wiiu_flip_mtla_us += wiiu_tb_us(wiiu_tb_now() - _vt4);

	LADT(7);
	LADT(9);

	LADT(10);

	{
		static GX2Texture dw_base[2];
		static int dw_armed;
		static unsigned dw_last;
		if (wiiu_sdl_rend && frame_counter - dw_last >= 30) {
			dw_last = frame_counter;
			static const struct { int tgt; char tag; }
				dw_ti[2] = {
				{ GX2_SCAN_TARGET_TV, 't' },
				{ GX2_SCAN_TARGET_DRC, 'd' } };
			for (int i = 0; i < 2; i++) {
				GX2Texture lt;
				memset(&lt, 0, sizeof lt);
				if (!GX2GetLastFrame(dw_ti[i].tgt, &lt)) {
					if (!dw_armed)
						continue;
					continue;
				}
				if (!dw_armed) {
					dw_base[i] = lt;
					if (i == 1) dw_armed = 1;
					continue;
				}
				if (dw_ti[i].tag == 't') {
					void *tv = NULL;
					uint32_t tvz = 0;
					extern int SDL_WiiUGetScanBuffers(
						SDL_Renderer *, void **,
						uint32_t *, void **, uint32_t *);
					if (wiiu_sdl_rend &&
					    SDL_WiiUGetScanBuffers(wiiu_sdl_rend,
						&tv, &tvz, NULL, NULL) == 0 && tv) {
						long off = (long)((char *)
							lt.surface.image -
							(char *)tv);
						static long prev_off = -2;
						if (off != prev_off) {
							prev_off = off;
						}
					}
				}
				GX2Texture cur = lt, base = dw_base[i];
				cur.surface.image = base.surface.image = NULL;
				cur.surface.mipmaps = base.surface.mipmaps = NULL;
				if (memcmp(&cur.surface, &base.surface,
						sizeof cur.surface)) {
					dw_base[i] = lt;
				}
			}
		}
	}
	LADT(11);




	wiiu_flip_mtlb_us += wiiu_tb_us(wiiu_tb_now() - _vt4);






#ifdef GX2_SPIKE
	{
		static int spike_readback = 0;
		if (frame_counter > 120 && spike_readback < 1) {
			int rw, rh;
			SDL_GetRendererOutputSize(wiiu_sdl_rend, &rw, &rh);
			uint32_t *pix = malloc((size_t)rw * rh * 4);
			if (pix &&
			    SDL_RenderReadPixels(wiiu_sdl_rend, NULL,
				SDL_PIXELFORMAT_RGBA8888, pix, rw * 4) == 0) {
				FILE *f = fopen(
					WS_SD_ROOT "/shots/gx2spike.ppm", "wb");
				if (f) {
					fprintf(f, "P6\n%d %d\n255\n", rw, rh);
					uint8_t *rb = malloc((size_t)rw * 3);
					for (int y = 0; y < rh; y++) {
						uint32_t *s = pix + y * rw;
						for (int x = 0; x < rw; x++) {
							rb[x*3+0] = s[x] >> 16;
							rb[x*3+1] = s[x] >> 8;
							rb[x*3+2] = s[x];
						}
						fwrite(rb, 3, rw, f);
					}
					free(rb);
					fclose(f);
					spike_readback++;
				}
			} else {
				SysPrintf("[gx2spike] readback failed\n");
				spike_readback++;
			}
			free(pix);
		}
	}
#endif
	{
		wiiu_prof_present_us += wiiu_tb_us(_vt4 - _vt3);
		unsigned pms = (unsigned)wiiu_tb_ms(_vt4 - _vt3);
		if (pms > 40) {
			if (s_present_gap_ms < 250) s_present_gap_ms *= 2;
			s_present_skip = pms > 2000 ? 60 : (int)(pms / 20);
			if (s_present_dropped > 50) {
				s_present_dropped = 0;
			}
		} else if (s_present_gap_ms > 8) {
			s_present_gap_ms -= 2;
		}
		s_present_next_ok = wiiu_tb_now()
			+ wiiu_ms_ticks(s_present_gap_ms);
	}
	{
		static int vtn;
		int pus = (int)wiiu_tb_us(_vt4 - _vt3);
		if (++vtn <= 40 || (vtn % 600) < 3 || pus > 20000)
			((void)0);
	}

	{   extern void wiiu_gx2w_commit(void);
	    wiiu_gx2w_commit(); }
	wiiu_flip_mtl_us += wiiu_tb_us(wiiu_tb_now() - _vt4);
}

static void menu_pause_loop(const void *vram, int stride, int bgr24, int x, int y, int w, int h)
{
	extern int wiiu_menu_active(void);
	extern int wiiu_menu_pause_poll(void);
	extern void wiiu_audio_silence(int);
	extern volatile unsigned int wiiu_emu_alive;
	extern int wiiu_vec_sweep_active(void);
	extern int stop, wiiu_cfg_has(const char *);
	extern void wiiu_menu_frame_hook(void);
	static int s_off = -1;
	if (!stop && !wiiu_backgrounded && !wiiu_os_quit) wiiu_menu_frame_hook();
	if (!wiiu_menu_active()) return;
	if (s_off < 0) s_off = wiiu_cfg_has("nomenupause") ? 1 : 0;
	if (s_off || stop || wiiu_backgrounded || wiiu_os_quit || wiiu_vec_sweep_active() ||
	    !wiiu_sdl_rend || w <= 0 || h <= 0)
		return;
	if (wiiu_menu_pause_poll())
		return;
	OSTime t0 = wiiu_tb_now();
	unsigned n = 0;
	SysPrintf("[pause] enter f=%d\n", s_frame_count);
	wiiu_audio_silence(1);
	while (wiiu_menu_active() && !stop && !wiiu_backgrounded && !wiiu_os_quit) {
		GX2WaitForVsync();
		wiiu_emu_alive++;
		if (wiiu_menu_pause_poll())
			break;
		if (!wiiu_menu_active())
			break;
		s_repeat_present = 1;
		sdl_vout_flip_impl(vram, stride, bgr24, x, y, w, h, 0);
		s_repeat_present = 0;
		n++;
	}
	s_repeat_present = 0;
	{ OSTime t1 = wiiu_tb_now();
	  s_present_next_ok = t1;
	  SysPrintf("[pause] leave f=%d presents=%u %llums\n", s_frame_count, n,
		    (unsigned long long)wiiu_tb_ms(t1 - t0)); }
}

static void sdl_vout_flip(const void *vram, int stride, int bgr24,
			      int x, int y, int w, int h, int dims_changed) {
	if (s_rehash_due > 0 && !wiiu_backgrounded) {
		if (--s_rehash_due == 0)
			wiiu_scanout_rehash();
	}
	sdl_vout_flip_impl(vram, stride, bgr24, x, y, w, h, dims_changed);
	menu_pause_loop(vram, stride, bgr24, x, y, w, h);
}

static void sdl_vout_close(void) {
	extern void wiiu_log_send(const char *);
	wiiu_log_send("[xvc] >tex\n");
	if (s_tex[0]) { SDL_DestroyTexture(s_tex[0]); s_tex[0] = NULL; }
	if (s_tex[1]) { SDL_DestroyTexture(s_tex[1]); s_tex[1] = NULL; }
	wiiu_log_send("[xvc] >rend\n");
	{ extern void wiiu_gx2gpu_winmem1_restore(void); wiiu_gx2gpu_winmem1_restore(); }
	if (wiiu_sdl_rend) { SDL_DestroyRenderer(wiiu_sdl_rend); wiiu_sdl_rend = NULL; }
	wiiu_log_send("[xvc] >win\n");
	if (wiiu_sdl_win) { SDL_DestroyWindow(wiiu_sdl_win); wiiu_sdl_win = NULL; }
	wiiu_log_send("[xvc] >quitss\n");
	SDL_QuitSubSystem(SDL_INIT_AUDIO | SDL_INIT_VIDEO);
	wiiu_log_send("[xvc] quitss done\n");
}

void wiiu_video_shutdown(void) {
	extern void wiiu_gx2gpu_shutdown(void);
	extern void wiiu_log_send(const char *);
	wiiu_log_send("[xvs] >gx2gpu\n");
	wiiu_gx2gpu_shutdown();
	wiiu_log_send("[xvs] >vclose\n");
	sdl_vout_close();
	wiiu_log_send("[xvs] vclose done\n");
}

void gc_vout_render(void) { }
void gx_vout_render(short canSwapFrameBuf) { (void)canSwapFrameBuf; }

int gc_vout_open(void) {
	memset(&pl_rearmed_cbs, 0, sizeof(pl_rearmed_cbs));
	pl_rearmed_cbs.pl_vout_open = sdl_vout_open;
	pl_rearmed_cbs.pl_vout_set_mode = sdl_vout_set_mode;
	pl_rearmed_cbs.pl_vout_flip = sdl_vout_flip;
	pl_rearmed_cbs.pl_vout_close = sdl_vout_close;
	pl_rearmed_cbs.gpu_hcnt = &hSyncCount;
	pl_rearmed_cbs.gpu_frame_count = &frame_counter;
	pl_rearmed_cbs.gpu_state_change = gpu_state_change;
	return 0;
}

int gx_vout_open(void) {
	gc_vout_open();
	return 0;
}

void DoBufferSwap(void) { }
void DoClearFrontBuffer(void) { }
void DoClearScreenBuffer(void) { }
unsigned long ulInitDisplay(void) { return 0; }
void CloseDisplay(void) { }
void CreatePic(unsigned char *pMem) { (void)pMem; }
void DestroyPic(void) { }
void DisplayPic(void) { }
void ShowGpuPic(void) { }
void ShowTextGpuPic(void) { }

extern void LIB_GPUrearmedCallbacks(const struct rearmed_cbs *cbs);
void plugin_call_rearmed_cbs(unsigned long autoDwActFixes, int cfgUseDithering) {
	(void)autoDwActFixes;
	(void)cfgUseDithering;

	gc_vout_open();

	pl_rearmed_cbs.gpu_peops.fFrameRateHz = 59.94146f;
	pl_rearmed_cbs.gpu_peops.dwFrameRateTicks = 0;
	{ extern int wiiu_cfg_has(const char *);
	  pl_rearmed_cbs.gpu_peops.iUseDither =
		1; }

	LIB_GPUrearmedCallbacks(&pl_rearmed_cbs);
}
