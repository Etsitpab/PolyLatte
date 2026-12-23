/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <coreinit/atomic.h>
#include "wiiu_paths.h"
#include <coreinit/debug.h>
#include <coreinit/exception.h>
#include <coreinit/thread.h>
#include <coreinit/screen.h>
#include <coreinit/memheap.h>
#include <coreinit/memexpheap.h>
#include <coreinit/memory.h>
#include <coreinit/time.h>
#include <coreinit/systeminfo.h>
#include <sysapp/launch.h>
#include <proc_ui/procui.h>
#include <whb/log.h>
#include "wiiu_cfg.h"
#include <nn/ac/ac_c.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_system.h>
#include <gx2/surface.h>

extern "C" const char *wiiu_build_id(void);
extern "C" void *SDL_WiiUGetWindowColorBuffer(SDL_Renderer *);
extern "C" int SDL_WiiUGetScanBuffers(SDL_Renderer *,
	void **, uint32_t *, void **, uint32_t *);
#include <stdio.h>
#include <string.h>

extern "C" {
#include "../../psxcommon.h"
#include "../../Gamecube/wiiSXconfig.h"
extern "C" void wiiu_winmem1_hint(void);

extern SDL_Window *wiiu_sdl_win;
extern SDL_Renderer *wiiu_sdl_rend;
extern void wiiu_lightrec_set_interp(int on);

int SysInit(void);
void SysReset(void);
void SysClose(void);
void SysStartCPU(void);
void WiiU_LogInit(int enableFile);
void SysPrintf(const char *fmt, ...);
const char *wiiu_pick_game_cpumode(void);
int wiiu_frame_count(void);
void wiiu_video_shutdown(void);
void wiiu_log_flush(void);
int wiiu_gx2gpu_ready(void);
int wiiu_quit_poll(void);
}

extern int wiiu_log_echo;
extern volatile unsigned int wiiu_emu_alive;
extern "C" volatile int wiiu_boot_stage;
extern "C" void wiiu_bstage(int, const char *);
extern volatile int wiiu_crashmenu;
extern "C" const char *wiiu_thr_tag(OSThread *t);
extern "C" void wiiu_main_thr_set(void);
extern "C" char *wiiu_lightrec_code_buffer(void);
extern "C" void wiiu_early_flags(void);
extern "C" volatile int wiiu_exiting;
extern "C" void wiiu_log_flush_safe(void);
extern "C" void wiiu_log_write_safe(const char *);
extern "C" void wiiu_log_write_safe_crash(const char *);
extern "C" int  wiiu_log_write_try(const char *);
extern "C" void wiiu_log_send(const char *);
extern "C" void wiiu_trace_ring_dump(const char *);
extern "C" void wiiu_hbc_start(void);
extern "C" void wiiu_crash_commit(const char *);
extern "C" void wiiu_wd_park_scan_request(void);
extern "C" void wiiu_wd_log(const char *);
extern "C" void wiiu_wd_log_start(void);
extern "C" void wiiu_wd_log_respawn(void);
extern "C" void _exit(int) __attribute__((noreturn));
extern "C" void wiiu_gx2gpu_shutdown(void);
extern "C" void wiiu_mark(const char *);
extern "C" void wiiu_audio_silence(int resume);
extern "C" volatile int wiiu_os_quit;
extern "C" volatile int wiiu_exit_menu_req;
extern "C" void wiiu_log_close_for_exit(void);
extern "C" int wiiu_exit_pending(void);
extern volatile int wiiu_wd_exit;
extern volatile int wiiu_wd_parked;

static void wiiu_exit_quiesce(void);
static int wiiu_os_forced_exit(void) {
	if (!wiiu_os_quit) return 0;
	wiiu_log_send("[xq] os-quit path\n");
	wiiu_exiting = 1;
	wiiu_audio_silence(0);
	SDL_CloseAudio();
	wiiu_log_send("[xq] audio closed\n");
	wiiu_exit_quiesce();
	wiiu_log_write_safe("[xq] quiesced\n");
	wiiu_mark("exit");
	SysPrintf("[boot] os-quit -> kernel reclaim exit\n");
	wiiu_log_write_safe("[xq] marked\n");
	OSSleepTicks(OSMillisecondsToTicks(20));
	wiiu_wd_exit = 1;
	wiiu_log_send("[xq] pre-exit\n");
	return 1;
}

static void wiiu_exit_quiesce(void) {
	wiiu_exiting = 1;
	wiiu_audio_silence(0);
	OSSleepTicks(4000000);
	if (!wiiu_os_quit)
		wiiu_gx2gpu_shutdown();
	wiiu_log_flush_safe();
}

static void wiiu_fatal_exception(const char *exName, OSContext *ctx) {
	static char buf[512];
	char sym0[64] = {0}, sym1[64] = {0};
	static int s_in_handler;
	if (s_in_handler) OSFatal("nested fault in crash handler");
	s_in_handler = 1;
	{ extern volatile unsigned int wiiu_sdl_pump_stage;
	  extern volatile unsigned wiiu_flip_stage;
	  extern volatile int wiiu_rel_stage;
	  extern volatile int wiiu_rh_stage;
	  MEMHeapHandle _m1 = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM1);
	  MEMHeapHandle _m2 = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM2);
	  MEMHeapHandle _fg = MEMGetBaseHeapHandle(MEM_BASE_HEAP_FG);
	uint32_t _i0 = 0;
	uint32_t *_pc = (uint32_t *)(uintptr_t)ctx->srr0;
	if ((uintptr_t)_pc >= 0x0c000000u && (uintptr_t)_pc < 0x12000000u)
		_i0 = *_pc;
	snprintf(buf, sizeof(buf),
		 "[CRASH] %s pc=%08x lr=%08x i0=%08x dar=%08x dsisr=%08x r1=%08x r3=%08x r4=%08x r5=%08x r29=%08x r30=%08x r31=%08x pstg=%u fstg=%u rlstg=%d rh=%d thr=%s m1=%08x-%08x m2=%08x-%08x fg=%08x-%08x\n",
		 exName, ctx->srr0, ctx->lr, _i0,
		 ctx->dar, ctx->dsisr, ctx->gpr[1], ctx->gpr[3], ctx->gpr[4], ctx->gpr[5],
		 ctx->gpr[29], ctx->gpr[30], ctx->gpr[31],
		 wiiu_sdl_pump_stage, wiiu_flip_stage, wiiu_rel_stage, wiiu_rh_stage,
		 wiiu_thr_tag(OSGetCurrentThread()),
		 _m1 ? *(uint32_t *)((char *)_m1 + 0x18) : 0,
		 _m1 ? *(uint32_t *)((char *)_m1 + 0x1c) : 0,
		 _m2 ? *(uint32_t *)((char *)_m2 + 0x18) : 0,
		 _m2 ? *(uint32_t *)((char *)_m2 + 0x1c) : 0,
		 _fg ? *(uint32_t *)((char *)_fg + 0x18) : 0,
		 _fg ? *(uint32_t *)((char *)_fg + 0x1c) : 0); }
	WHBLogPrintf("%s", buf);
	WHBLogPrintf("%s", buf);
	wiiu_log_write_safe_crash(buf);
	OSGetSymbolName(ctx->srr0, sym0, sizeof(sym0));
	OSGetSymbolName(ctx->lr,   sym1, sizeof(sym1));
	WHBLogPrintf("[CRASH2] pc=%08x %s lr=%08x %s dar=%08x thr=%s\n",
		     ctx->srr0, sym0, ctx->lr, sym1, ctx->dar,
		     wiiu_thr_tag(OSGetCurrentThread()));
	WHBLogPrintf("[CRASH2] pc=%08x %s lr=%08x %s dar=%08x thr=%s\n",
		     ctx->srr0, sym0, ctx->lr, sym1, ctx->dar,
		     wiiu_thr_tag(OSGetCurrentThread()));
	{ snprintf(buf, sizeof(buf),
		   "[CRASHSYM] pc=%08x %s lr=%08x %s dar=%08x thr=%s\n",
		   ctx->srr0, sym0, ctx->lr, sym1, ctx->dar,
		   wiiu_thr_tag(OSGetCurrentThread()));
	  wiiu_log_write_safe_crash(buf);
	  OSSleepTicks(OSMillisecondsToTicks(300)); }
	{ MEMHeapHandle hm1 = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM1);
	  MEMHeapHandle hm2 = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM2);
	  MEMHeapHandle hfg = MEMGetBaseHeapHandle(MEM_BASE_HEAP_FG);
	  snprintf(buf, sizeof(buf),
		  "[CREG] r0=%08x r5=%08x r6=%08x r7=%08x r8=%08x r9=%08x r10=%08x r11=%08x r12=%08x r29=%08x r30=%08x r31=%08x\n",
		  ctx->gpr[0], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7],
		  ctx->gpr[8], ctx->gpr[9], ctx->gpr[10], ctx->gpr[11],
		  ctx->gpr[12], ctx->gpr[29], ctx->gpr[30], ctx->gpr[31]);
	  WHBLogPrintf("%s", buf);
	  wiiu_log_write_safe_crash(buf);
	  snprintf(buf, sizeof(buf),
		  "[CMAP] mem1=%08x-%08x mem2=%08x-%08x fg=%08x-%08x\n",
		  hm1 ? *(uint32_t *)((char *)hm1 + 0x18) : 0,
		  hm1 ? *(uint32_t *)((char *)hm1 + 0x1c) : 0,
		  hm2 ? *(uint32_t *)((char *)hm2 + 0x18) : 0,
		  hm2 ? *(uint32_t *)((char *)hm2 + 0x1c) : 0,
		  hfg ? *(uint32_t *)((char *)hfg + 0x18) : 0,
		  hfg ? *(uint32_t *)((char *)hfg + 0x1c) : 0);
	  WHBLogPrintf("%s", buf);
	  WHBLogPrintf("%s", buf);
	  wiiu_log_write_safe_crash(buf); }
	{
		uint32_t sp = ctx->gpr[1];
		char bt[384]; int n = snprintf(bt, sizeof(bt), "[CRASHBT] pc=%08x lr=%08x frames:", ctx->srr0, ctx->lr);
		for (int i = 0; i < 16 && sp >= 0x10000000 && sp < 0x40000000 && !(sp & 7) && n < (int)sizeof(bt)-24; i++) {
			uint32_t prev = *(uint32_t *)(sp);
			uint32_t ret = *(uint32_t *)(sp + 4);
			n += snprintf(bt + n, sizeof(bt) - n, " %08x", ret);
			if (prev <= sp) break;
			sp = prev;
		}
		WHBLogPrintf("%s\n", bt);
		WHBLogPrintf("%s\n", bt);
		wiiu_log_write_safe_crash(bt);
	}
	snprintf(buf, sizeof(buf),
		 "PolyLatte CRASH\n"
		 "Exception: %s\n"
		 "PC (SRR0): 0x%08X  %s\n"
		 "LR:        0x%08X  %s\n"
		 "DAR:       0x%08X\n"
		 "DSISR:     0x%08X\n"
		 "r1(SP):    0x%08X\n",
		 exName, ctx->srr0, sym0, ctx->lr, sym1,
		 ctx->dar, ctx->dsisr, ctx->gpr[1]);
	wiiu_log_write_safe_crash(buf);
	wiiu_crash_commit(exName);
	if (wiiu_crashmenu) {
		WHBLogPrintf("[CRASH] crashmenu armed — forced _exit\n");
		_exit(0);
	}
	OSFatal(buf);
}
static BOOL wiiu_exc_dsi(OSContext *c)   { wiiu_fatal_exception("DSI",   c); return FALSE; }
static BOOL wiiu_exc_isi(OSContext *c)   { wiiu_fatal_exception("ISI",   c); return FALSE; }
static BOOL wiiu_exc_prog(OSContext *c)  { wiiu_fatal_exception("PROG",  c); return FALSE; }
static BOOL wiiu_exc_align(OSContext *c) { wiiu_fatal_exception("ALIGN", c); return FALSE; }
static BOOL wiiu_exc_mchk(OSContext *c)  { wiiu_fatal_exception("MCHK",  c); return FALSE; }
static void wiiu_install_exception_handler(void) {
	OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_GLOBAL_ALL_CORES,
				 OS_EXCEPTION_TYPE_DSI,           wiiu_exc_dsi);
	OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_GLOBAL_ALL_CORES,
				 OS_EXCEPTION_TYPE_ISI,           wiiu_exc_isi);
	OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_GLOBAL_ALL_CORES,
				 OS_EXCEPTION_TYPE_PROGRAM,       wiiu_exc_prog);
	OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_GLOBAL_ALL_CORES,
				 OS_EXCEPTION_TYPE_ALIGNMENT,     wiiu_exc_align);
	OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_GLOBAL_ALL_CORES,
				 OS_EXCEPTION_TYPE_MACHINE_CHECK, wiiu_exc_mchk);
}

__attribute__((constructor(101)))
static void wiiu_early_probe(void) {
	WHBLogPrintf("[ctor] static-init reached; build %s %s (%s)\n",
		     __DATE__, __TIME__, wiiu_build_id());
	wiiu_install_exception_handler();
}

volatile int wiiu_wd_disarm = 0;
extern volatile unsigned wiiu_flip_stage;
extern "C" {
extern unsigned long long wiiu_tb_now(void);
extern unsigned long long wiiu_tb_us(unsigned long long dt);
}
volatile int wiiu_wd_exit = 0;
static OSThread  wd_thread;
static uint8_t   wd_stack[64 * 1024] __attribute__((aligned(16)));
static void wiiu_bootviz(uint32_t colour, const char *label);
static int32_t   wd_main(int32_t argc, const char *argv[]) {
	(void)argc; (void)argv;
	extern volatile int wiiu_launch_issued;
	extern volatile int wiiu_sysmenu_req;

	unsigned int grace_pstg = 0; int grace_same = 0, grace_rpt = 0;
	int nokill0;
	nokill0 = 0;
	for (int i = 0; i < 60; i++) {
		if (wiiu_wd_exit) { wiiu_wd_parked = 1; return 0; }
		if (wiiu_wd_disarm) break;
		if (wiiu_emu_alive != 0) break;
		extern volatile unsigned int wiiu_sdl_pump_stage;
		unsigned int ps = wiiu_sdl_pump_stage;
		if (ps != 0 && ps != 27 && ps == grace_pstg && ++grace_same >= 3 &&
		    !grace_rpt) {
			grace_rpt = 1;
			extern volatile unsigned int wiiu_quit_stage;
			extern volatile int wiiu_backgrounded;
			char wmsg[160];
			snprintf(wmsg, sizeof(wmsg),
				 "[wd] boot wedge: pstg=%u qstg=%u bg=%d",
				 ps, wiiu_quit_stage, wiiu_backgrounded);
			strcat(wmsg, "\n");
			wiiu_bootviz(0x000000, wmsg);
			wiiu_log_send(wmsg);
			wiiu_log_write_try(wmsg);
			wiiu_wd_log(wmsg);
		}
		if (ps != grace_pstg) { grace_pstg = ps; grace_same = 0; }
		OSSleepTicks(OSMillisecondsToTicks(2000));
	}
	if (!wiiu_wd_disarm && wiiu_emu_alive == 0) {
		extern volatile unsigned int wiiu_sdl_pump_stage;
		extern volatile unsigned int wiiu_quit_stage;
		extern volatile int wiiu_backgrounded;
		char wmsg[160];
		snprintf(wmsg, sizeof(wmsg),
			 "[wd] CPU never started: pstg=%u qstg=%u bg=%d bstg=%d",
			 wiiu_sdl_pump_stage, wiiu_quit_stage, wiiu_backgrounded,
			 wiiu_boot_stage);
		strcat(wmsg, "\n");
		wiiu_bootviz(0x000000, wmsg);
		wiiu_log_send(wmsg);
		wiiu_log_write_try(wmsg);
		wiiu_wd_log(wmsg);
		if (nokill0) {
			WHBLogPrintf("[boot] watchdog: CPU never started — test-run: parked\n");
			for (int k = 0; wiiu_emu_alive == 0 && !wiiu_wd_exit; k++) {
				char pm[96];
				snprintf(pm, sizeof pm, "[wd] never-started parked t+%ds bstg=%d\n",
					 120 + 10 * k, wiiu_boot_stage);
				wiiu_log_send(pm);
				WHBLogPrintf("%s", pm);
				OSSleepTicks(OSMillisecondsToTicks(10000));
			}
			if (wiiu_wd_exit) { wiiu_wd_parked = 1; return 0; }
			WHBLogPrintf("[boot] watchdog: CPU started late (bstg=%d)\n", wiiu_boot_stage);
		} else {
		WHBLogPrintf("[boot] watchdog: CPU never started — forced _exit\n");
		_exit(0);
		}
	}

	unsigned int last = wiiu_emu_alive;
	int stalled = 0, exit_ticks = 0, wl_req = 0, eb_ticks = 0;
	int nokill;
	nokill = 0;
	for (;;) {
		OSSleepTicks(OSMillisecondsToTicks(2000));
		if (wiiu_sysmenu_req) {
			wiiu_sysmenu_req = 0;
			if (OSCompareAndSwapAtomic((uint32_t *)&wiiu_launch_issued, 0, 1)) {
				wiiu_log_send("[xw] sysmenu req\n");
				SYSLaunchMenu();
				wiiu_log_send("[xw] sysmenu ret\n");
			}
		}
		if (wiiu_exiting) {
			if (++exit_ticks >= 12) {
				char m[96];
				snprintf(m, sizeof m,
					 "[wd] exit wedged %ds — forced _exit\n",
					 exit_ticks * 2);
				wiiu_bootviz(0x000000, m);
				for (int k = 0; k < 3; k++) {
					wiiu_log_send(m);
					OSSleepTicks(OSMillisecondsToTicks(20));
				}
				wiiu_wd_parked = 1;
				_exit(0);
			}
			continue;
		}
		if (wiiu_wd_exit) { wiiu_wd_parked = 1; return 0; }
		if (wiiu_wd_disarm) { wiiu_wd_parked = 1; return 0; }
		unsigned int cur = wiiu_emu_alive;
		{ extern volatile int wiiu_backgrounded;
		  int parked = wiiu_backgrounded;
		if (cur == last) {
			if (stalled == 3 || stalled == 8) {
				wiiu_trace_ring_dump("stall");
			}
			if (stalled >= 1) {
				extern volatile unsigned int wiiu_sdl_pump_stage;
				extern volatile unsigned int wiiu_quit_stage;
				extern volatile unsigned int wiiu_emu_calls;
				extern volatile unsigned int wiiu_vec_pos;
				extern volatile int wiiu_rel_stage;
				extern volatile int wiiu_rh_stage;
				extern int wiiu_leg_dead[3];
				extern unsigned wiiu_log_unflushed;
				extern size_t wiiu_log_buf_len;
				extern volatile int wiiu_freeze_site;
				char wmsg[240];
				snprintf(wmsg, sizeof(wmsg),
					 "[wd] cpu stalled x%d: bstg=%d pstg=%u qstg=%u bg=%d alive=%u calls=%u fstg=%u rlstg=%d rh=%d vpos=%u.%02u leg=%d%d%d site=%d unfl=%u buf=%u",
					 stalled, wiiu_boot_stage,
					 wiiu_sdl_pump_stage, wiiu_quit_stage,
					 parked, cur, wiiu_emu_calls,
					 wiiu_flip_stage, wiiu_rel_stage, wiiu_rh_stage,
					 wiiu_vec_pos >> 8, wiiu_vec_pos & 0xff,
					 wiiu_leg_dead[0], wiiu_leg_dead[1],
					 wiiu_leg_dead[2],
					 (int)wiiu_freeze_site,
					 wiiu_log_unflushed, (unsigned)wiiu_log_buf_len);
				if (parked) {
					char pst[48];
					snprintf(pst, sizeof(pst), " run=%d sht=%d",
						 ProcUIIsRunning(), ProcUIInShutdown());
					strcat(wmsg, pst);
				}
				strcat(wmsg, "\n");
				wiiu_bootviz(0x000000, wmsg);
				OSReport("%s", wmsg);
				wiiu_log_send(wmsg);
				wiiu_log_send(wmsg);
				wiiu_log_write_try(wmsg);
				wiiu_wd_log(wmsg);
			}
			if (++stalled >= 15 && !parked && !nokill) {
				SysPrintf("[wd] cpu wedged — forced _exit (bstg=%d)\n", wiiu_boot_stage);
				wiiu_log_flush();
				WHBLogPrintf("[boot] watchdog: CPU thread wedged — forced _exit\n");
				wiiu_wd_parked = 1;
				_exit(0);
			}
			if (parked && stalled >= 15) {
				int run = ProcUIIsRunning(), sht = ProcUIInShutdown();
				if (!run || sht) {
					char am[96];
					snprintf(am, sizeof(am),
						 "[wd] parked+abandoned: run=%d sht=%d stalled=%d\n",
						 run, sht, stalled);
					wiiu_log_send(am);
					wiiu_log_send(am);
					wiiu_log_write_try(am);
					wiiu_wd_log(am);
					WHBLogPrintf("[boot] watchdog: parked+abandoned — forced _exit\n");
					if (!wiiu_wd_exit) {
						wiiu_wd_parked = 1;
						_exit(0);
					}
				}
				{
					extern volatile int wiiu_sdl_hasfg;
					extern volatile int wiiu_sdl_enteringbg;
					extern volatile unsigned int wiiu_sdl_pump_stage;
					int fg = wiiu_sdl_hasfg, eb = wiiu_sdl_enteringbg;
					if (fg || eb) {
						char am[112];
						snprintf(am, sizeof(am),
							 "[wd] parked+transition-held: hasfg=%d ebg=%d pstg=%u stalled=%d\n",
							 fg, eb, wiiu_sdl_pump_stage, stalled);
						wiiu_log_send(am);
						wiiu_log_send(am);
						wiiu_log_write_try(am);
						wiiu_wd_log(am);
						WHBLogPrintf("[boot] watchdog: transition never completed — forced _exit\n");
						if (!wiiu_wd_exit) {
							wiiu_wd_parked = 1;
							_exit(0);
						}
					}
				}
				{
					extern volatile int wiiu_wd_park_scan_done;
					extern volatile OSTime wiiu_wd_park_tmp_ticks;
					if (!wl_req || (wiiu_wd_park_scan_done &&
					    (stalled % 30) == 0)) {
						wl_req = 1;
						wiiu_wd_park_scan_done = 0;
						wiiu_wd_park_scan_request();
					} else if (wiiu_wd_park_scan_done &&
						   wiiu_wd_park_tmp_ticks &&
						   OSGetTime() - wiiu_wd_park_tmp_ticks <
						   OSMillisecondsToTicks(180000)) {
						char am[96];
						snprintf(am, sizeof(am),
							 "[wd] parked+wiiload-staged tmp ticks=%llu now=%llu\n",
							 (unsigned long long)wiiu_wd_park_tmp_ticks,
							 (unsigned long long)OSGetTime());
						wiiu_log_send(am);
						wiiu_log_send(am);
						wiiu_log_write_try(am);
						wiiu_wd_log(am);
						WHBLogPrintf("[boot] watchdog: parked+wiiload-staged — forced _exit\n");
						if (!wiiu_wd_exit) {
							wiiu_wd_parked = 1;
							_exit(0);
						}
					}
				}
			} else if (!parked && wl_req) {
				extern volatile int wiiu_wd_park_scan_done;
				extern volatile OSTime wiiu_wd_park_tmp_ticks;
				wiiu_wd_park_scan_done = 0;
				wiiu_wd_park_tmp_ticks = 0;
				wl_req = 0;
			}
		} else {
			stalled = 0;
			last = cur;
		}
		}

		{
			extern volatile int wiiu_sdl_enteringbg;
			if (wiiu_sdl_enteringbg) {
				if (++eb_ticks >= 30) {
					char am[112];
					snprintf(am, sizeof(am),
						 "[wd] enteringbg held %ds — DrawDoneRelease never landed, forced _exit\n",
						 eb_ticks * 2);
					wiiu_bootviz(0x000000, am);
					wiiu_log_send(am);
					wiiu_log_send(am);
					wiiu_log_write_try(am);
					wiiu_wd_log(am);
					WHBLogPrintf("[boot] watchdog: release handshake stuck — forced _exit\n");
					wiiu_wd_parked = 1;
					_exit(0);
				}
			} else eb_ticks = 0;
		}

		{
			extern volatile unsigned wiiu_wd_post_seq,
				wiiu_wd_drain_seq;
			static unsigned drain_prev;
			static int drain_idle;
			if (wiiu_wd_drain_seq != drain_prev) {
				drain_prev = wiiu_wd_drain_seq;
				drain_idle = 0;
			} else if (wiiu_wd_post_seq > wiiu_wd_drain_seq &&
				   ++drain_idle >= 8) {
				drain_idle = 0;
				wiiu_wd_log_respawn();
				char mg[80];
				snprintf(mg, sizeof mg,
					 "[wd] helper stalled — respawn post=%u drain=%u\n",
					 wiiu_wd_post_seq, wiiu_wd_drain_seq);
				wiiu_log_send(mg);
				wiiu_log_write_try(mg);
			}
		}
	}
}
static void wd_start(void) {
	wiiu_wd_log_start();
	if (OSCreateThread(&wd_thread, wd_main, 0, NULL,
			   wd_stack + sizeof(wd_stack), sizeof(wd_stack), 8,
			   OS_THREAD_ATTRIB_AFFINITY_CPU2))
		OSResumeThread(&wd_thread);
}

extern "C" OSThread *wiiu_wd_thr(void) { return &wd_thread; }

static int  wiiu_bootviz_inited = 0;
static void wiiu_bootviz(uint32_t colour, const char *label) { (void)colour; (void)label; }
static void wiiu_bootviz_off(void) {
	if (wiiu_bootviz_inited) {
		OSScreenEnableEx(SCREEN_TV, FALSE);
		OSScreenEnableEx(SCREEN_DRC, FALSE);
		OSScreenShutdown();
		wiiu_bootviz_inited = 0;
	}
}

extern "C" void wiiu_menu_home_request(void);
static uint32_t wiiu_home_denied_cb(void *) {
	wiiu_menu_home_request();
	return 0;
}

int main(int argc, char *argv[]) {
	(void)argc;
	(void)argv;

	wiiu_main_thr_set();
	WHBLogPrintf("[boot] main() reached\n");

	wd_start();
	WHBLogPrintf("[boot] watchdog armed\n");

	{ MEMHeapHandle _m1 = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM1);
	  MEMHeapHandle _m2 = MEMGetBaseHeapHandle(MEM_BASE_HEAP_MEM2);
	  MEMHeapHandle _fg = MEMGetBaseHeapHandle(MEM_BASE_HEAP_FG);
	  uint32_t _fb = 0, _fbs = 0, _ffa = 0, _ffas = 0;
	  OSGetForegroundBucket(&_fb, &_fbs);
	  OSGetForegroundBucketFreeArea(&_ffa, &_ffas);
	  WHBLogPrintf("[boot] arena m1=%08x-%08x m2=%08x-%08x fg=%08x-%08x "
		       "fgbucket=%08x+%08x fgfree=%08x+%08x\n",
		       _m1 ? *(uint32_t *)((char *)_m1 + 0x18) : 0,
		       _m1 ? *(uint32_t *)((char *)_m1 + 0x1c) : 0,
		       _m2 ? *(uint32_t *)((char *)_m2 + 0x18) : 0,
		       _m2 ? *(uint32_t *)((char *)_m2 + 0x1c) : 0,
		       _fg ? *(uint32_t *)((char *)_fg + 0x18) : 0,
		       _fg ? *(uint32_t *)((char *)_fg + 0x1c) : 0,
		       _fb, _fbs, _ffa, _ffas);
	  { uint32_t _b1 = 0, _s1 = 0, _b2 = 0, _s2 = 0;
	    OSGetMemBound(OS_MEM1, &_b1, &_s1);
	    OSGetMemBound(OS_MEM2, &_b2, &_s2);
	    WHBLogPrintf("[boot] membound mem1=%08x+%08x mem2=%08x+%08x\n",
			 _b1, _s1, _b2, _s2); }
	  { extern uint8_t globalVram[];
	    WHBLogPrintf("[boot] textbase &main=%08x globalVram=%08x codebuf=%08x\n",
			 (uint32_t)(uintptr_t)&main,
			 (uint32_t)(uintptr_t)globalVram,
			 (uint32_t)(uintptr_t)wiiu_lightrec_code_buffer()); }
	  }

	wiiu_bootviz(0x003355FF, "PolyLatte boot 1: main");
	wiiu_bootviz(0x006677FF, "PolyLatte boot 3");

	WiiU_LogInit(1);
	WHBLogPrintf("[boot] SD/FS log init done\n");
	wiiu_mark("boot:loginit");
	wiiu_bootviz(0x660077FF, "PolyLatte boot 4: fs");
	OSReport("[WiiStation] main() entered build %s\n", wiiu_build_id());

	memset(&Config, 0, sizeof(Config));
	Config.Cpu = DYNACORE_DYNAREC;
	Config.HLE = BIOS_HLE;
	Config.PsxType = PSX_TYPE_NTSC;
	Config.Xa = 0;
	Config.Sio = 0;
	Config.Mdec = 0;
	Config.Cdda = 0;
	Config.AsyncCD = 0;
	Config.SpuIrq = 0;
	Config.RCntFix = 0;
	Config.VSyncWA = 0;
	Config.pR3000Fix = 0;
	Config.icache_emulation = 0;
	Config.DisableStalls = 0;
	Config.PreciseExceptions = 0;
	Config.cycle_multiplier = CYCLE_MULT_DEFAULT;

	{
		char m[32] = "";
		FILE *cf = fopen(WS_SD_ROOT "/cpumode.txt", "r");
		if (cf) {
			if (fscanf(cf, "%31s", m) != 1) m[0] = 0;
			fclose(cf);
		}
		const char *gm = wiiu_pick_game_cpumode();
		if (gm && *gm) {
			strncpy(m, gm, sizeof(m) - 1); m[sizeof(m) - 1] = 0;
			SysPrintf("[WiiStation] per-game cpumode -> %s\n", m);
		}
		if (m[0]) {
			if (!strcmp(m, "interp"))           Config.Cpu = DYNACORE_INTERPRETER;
			else if (!strcmp(m, "linterp")) { Config.Cpu = DYNACORE_DYNAREC; wiiu_lightrec_set_interp(1); }
			else if (!strcmp(m, "jit"))       { Config.Cpu = DYNACORE_DYNAREC; wiiu_lightrec_set_interp(0); }
			else if (!strcmp(m, "dynarec_old")) Config.Cpu = DYNACORE_DYNAREC_OLD;
			SysPrintf("[WiiStation] cpumode=%s -> Config.Cpu=%d\n", m, (int)Config.Cpu);
		}
	}

	WHBLogPrintf("[boot] pre-SDL_Init\n");
	wiiu_bootviz(0x666600FF, "PolyLatte boot 5: pre-SDL");
	wiiu_bootviz_off();
	OSEnableHomeButtonMenu(FALSE);
	if (SDL_Init(SDL_INIT_VIDEO) < 0) {
		OSReport("[WiiStation] SDL_Init failed: %s\n", SDL_GetError());
		WHBLogPrintf("[boot] SDL_Init failed: %s\n", SDL_GetError());
		return -1;
	}
	WHBLogPrintf("[boot] SDL_Init ok\n");
	ProcUIRegisterCallback(PROCUI_CALLBACK_HOME_BUTTON_DENIED, wiiu_home_denied_cb, NULL, 100);
	int win_w = 1280, win_h = 720;
	{ SDL_DisplayMode dm;
	  if (SDL_GetCurrentDisplayMode(0, &dm) == 0 && dm.w > 0 && dm.h > 0) {
		win_w = dm.w; win_h = dm.h;
	  }
	  WHBLogPrintf("[boot] tv display %dx%d\n", win_w, win_h); }
	wiiu_sdl_win = SDL_CreateWindow("PolyLatte",
		SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		win_w, win_h, 0);
	if (!wiiu_sdl_win) {
		OSReport("[WiiStation] SDL_CreateWindow failed: %s\n", SDL_GetError());
		WHBLogPrintf("[boot] SDL_CreateWindow failed: %s\n", SDL_GetError());
		return -1;
	}
	wiiu_winmem1_hint();
	wiiu_sdl_rend = SDL_CreateRenderer(wiiu_sdl_win, -1, 0);
	if (!wiiu_sdl_rend) {
		OSReport("[WiiStation] SDL_CreateRenderer failed: %s\n", SDL_GetError());
		WHBLogPrintf("[boot] SDL_CreateRenderer failed: %s\n", SDL_GetError());
		return -1;
	}
	WHBLogPrintf("[boot] window+renderer up\n");
	{
		void *tvb = NULL, *drb = NULL;
		uint32_t tvz = 0, drz = 0;
		GX2ColorBuffer *cb = (GX2ColorBuffer *)
			SDL_WiiUGetWindowColorBuffer(wiiu_sdl_rend);
		SDL_WiiUGetScanBuffers(wiiu_sdl_rend,
			&tvb, &tvz, &drb, &drz);
		if (cb)
			WHBLogPrintf("[cbdesc] img=%p %ux%u p%u fmt=%x "
				"tile=%u imgsz=%u\n",
				cb->surface.image, cb->surface.width,
				cb->surface.height, cb->surface.pitch,
				cb->surface.format, cb->surface.tileMode,
				cb->surface.imageSize);
		WHBLogPrintf("[cbdesc] reg tv=%p z=%u drc=%p z=%u\n",
			tvb, tvz, drb, drz);
	}

	OSReport("[WiiStation] Calling SysInit\n");
	WHBLogPrintf("[boot] calling SysInit\n");
	wiiu_mark("boot:presysinit");
	if (SysInit() != 0) {
		OSReport("[WiiStation] SysInit failed\n");
		WHBLogPrintf("[boot] SysInit FAILED\n");
		return -1;
	}
	OSReport("[WiiStation] SysInit OK, starting CPU\n");
	WHBLogPrintf("[boot] SysInit OK, starting CPU\n");
	wiiu_mark("boot:sysinit-ok");
	wiiu_bstage(20, "SysInit OK");
	WHBLogPrintf("[boot] SysStartCPU\n");
	SysStartCPU();

	WHBLogPrintf("[boot] cpu running; watchdog stays armed\n");

	WHBLogPrintf("[boot] CPU loop returned — quitting cleanly\n");
	if (!wiiu_os_quit)
		OSReport("[WiiStation] CPU loop returned\n");
	if (wiiu_exit_menu_req || wiiu_exit_pending()) {
		wiiu_exit_menu_req = 0;
		wiiu_log_close_for_exit();
		wiiu_video_shutdown();
		wiiu_os_quit = 1;
	}
	if (wiiu_os_forced_exit())
		return 0;
	wiiu_log_write_safe("[xq] tail quiesce\n");
	wiiu_exit_quiesce();
	wiiu_log_write_safe("[xq] quiesced\n");
	wiiu_mark("exit");
	wiiu_log_write_safe("[xq] marked\n");
	OSSleepTicks(OSMillisecondsToTicks(20));
	wiiu_wd_exit = 1;
	if (!wiiu_quit_poll()) {
		wiiu_log_write_safe("[xq] pre-shutdown\n");
		wiiu_video_shutdown();
		wiiu_log_write_safe("[xq] shutdown done\n");
	}
	return 0;
}
