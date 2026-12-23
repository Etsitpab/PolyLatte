/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <coreinit/atomic.h>
#include "wiiu_paths.h"
#include <coreinit/debug.h>
#include <coreinit/thread.h>
#include <coreinit/codegen.h>
#include <coreinit/time.h>
#include <vpad/input.h>
#include <padscore/kpad.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>
#include <time.h>
#include "wiiu_cfg.h"
#include "wiiu_sdscan.h"

extern "C" {

#include "../../psxcommon.h"
#include "../../Gamecube/wiiSXconfig.h"
#include "../../r3000a.h"
#include "../../gpu.h"
#include "wiiu_freeze_site.h"
#include "wiiu_padseat.h"
#include "wiiu_padroute.h"
#include "wiiu_padmap.h"
#include "wiiu_padlay.h"
#include "../../psxcounters.h"

PcsxConfig Config;

#include <coreinit/filesystem.h>
#include <coreinit/memdefaultheap.h>
#include <coreinit/messagequeue.h>
#include <coreinit/mutex.h>
#include <sysapp/launch.h>
#include <whb/sdcard.h>
#include <whb/log.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

int wiiu_log_echo = 0;
extern int wiiu_verbose;
#define CR_RING_N 64
#define CR_LINE 160
static char cr_ring[CR_RING_N][CR_LINE];
static uint32_t cr_ring_ms[CR_RING_N];
static volatile int32_t cr_head;
static OSTime cr_t0;
extern "C" void wiiu_crash_ring_add(const char *m)
{
	char t[CR_LINE];
	size_t n = strlen(m);
	if (n > sizeof t - 1) n = sizeof t - 1;
	while (n && (m[n - 1] == '\n' || m[n - 1] == '\r')) n--;
	memcpy(t, m, n);
	t[n] = 0;
	int32_t h = cr_head;
	if (h && !strcmp(cr_ring[(uint32_t)(h - 1) % CR_RING_N], t)) return;
	OSTime now = OSGetSystemTime();
	if (!cr_t0) cr_t0 = now;
	uint32_t i = (uint32_t)OSAddAtomic(&cr_head, 1) % CR_RING_N;
	cr_ring_ms[i] = (uint32_t)OSTicksToMilliseconds(now - cr_t0);
	memcpy(cr_ring[i], t, n + 1);
}
extern "C" uint32_t wiiu_crash_ring_snapshot(char *out, size_t cap)
{
	uint32_t h = (uint32_t)cr_head, n = 0;
	uint32_t start = h > CR_RING_N ? h - CR_RING_N : 0;
	for (uint32_t k = start; k < h && n + 8 < cap; k++) {
		uint32_t i = k % CR_RING_N, ms = cr_ring_ms[i];
		n += (uint32_t)snprintf(out + n, cap - n, "[%4u.%03u] %.*s\n",
					ms / 1000, ms % 1000, CR_LINE - 1, cr_ring[i]);
		if (n > cap - 1) n = (uint32_t)(cap - 1);
	}
	return n;
}
extern "C" void wiiu_log_send(const char *msg) { wiiu_crash_ring_add(msg); }
extern "C" void wiiu_trace_ring_add(const char *m) { (void)m; }
extern "C" void wiiu_trace_ring_dump(const char *why) { (void)why; }
int wiiu_log_ts = -1;
static OSTime wiiu_log_t0;
OSTime wiiu_epoch_ticks = 0;
static OSTime wiiu_epoch_now(void) {
	OSTime n = OSGetSystemTime();
	if (!wiiu_epoch_ticks) wiiu_epoch_ticks = n;
	return n;
}
int wiiu_verbose = -1;
static int wiiu_noisy_line(const char *s)
{
	static const char *const noisy[] = {
		"[bvec]", "[bputs]", "[cirq]", "[cdr]", "[d4chcr]",
		"[d4run]", "[d4int]", "[wrp]", "[irqfire]", "[sm]",
		"[nib]", "[pump]", "[vgeo]", "[lr]", "[blk]", "[scr]",
		"[padinj]", NULL };
	for (int i = 0; noisy[i]; i++)
		if (!strncmp(s, noisy[i], strlen(noisy[i])))
			return 1;
	{
		const char *p = s;
		int any = 0;
		while (*p == ' ') p++;
		for (; *p && *p != '\n' && *p != '\r'; p++) {
			char c = *p;
			if (c == ' ') continue;
			if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f') &&
			    !(c >= 'A' && c <= 'F'))
				return 0;
			any = 1;
		}
		if (any)
			return 1;
	}
	return 0;
}

static FSClient    wiiu_fs_client;
static FSCmdBlock  wiiu_fs_cmd;
static FSCmdBlock  wiiu_fs_cmd_cpu;
static int         wiiu_fs_inited = 0;
extern "C" const char *wiiu_build_id(void);
static FSClient       cr_client;
static FSCmdBlock     cr_cmd;
static int            cr_client_up;
static FSAsyncResult  cr_async;
static OSMessageQueue cr_ioq;
static OSMessage      cr_ioqbuf[2];
static char           cr_text[3072];
static volatile int32_t cr_tlen;
static volatile int32_t cr_busy;
static uint8_t        cr_file[16384] __attribute__((aligned(64)));
extern "C" void wiiu_crash_add(const char *m)
{
	size_t n = strlen(m);
	int32_t at = OSAddAtomic(&cr_tlen, (int32_t)n);
	if (at < 0 || (size_t)at + n >= sizeof cr_text) return;
	memcpy(cr_text + at, m, n);
}
extern "C" void wiiu_crash_sink_init(void)
{
	if (cr_client_up || !wiiu_fs_inited) return;
	OSInitMessageQueue(&cr_ioq, cr_ioqbuf, 2);
	if (FSAddClient(&cr_client, FS_ERROR_FLAG_NONE) < 0) return;
	FSInitCmdBlock(&cr_cmd);
	cr_client_up = 1;
}
extern "C" void wiiu_crash_sink_close(void)
{
	if (!cr_client_up) return;
	cr_client_up = 0;
	FSDelClient(&cr_client, FS_ERROR_FLAG_NONE);
}
static FSAsyncData *cr_async_data(void)
{
	cr_async.asyncData.callback = NULL;
	cr_async.asyncData.param = 0;
	cr_async.asyncData.ioMsgQueue = &cr_ioq;
	return &cr_async.asyncData;
}
static int cr_wait(int budget_ms)
{
	for (int waited = 0; ; waited += 5) {
		OSMessage m;
		if (OSReceiveMessage(&cr_ioq, &m, OS_MESSAGE_FLAGS_NONE)) return 0;
		if (waited >= budget_ms) return 1;
		OSSleepTicks(OSMillisecondsToTicks(5));
	}
}
extern "C" void wiiu_crash_commit(const char *why)
{
	extern volatile int wiiu_os_quit;
	if (!cr_client_up || wiiu_os_quit) return;
	if (OSAddAtomic(&cr_busy, 1) != 0) return;
	size_t n = (size_t)snprintf((char *)cr_file, sizeof cr_file,
		"PolyLatte crash report\nbuild: %s\nreason: %s\n\n",
		wiiu_build_id(), why);
	size_t tl = (size_t)cr_tlen;
	if (tl > sizeof cr_text - 1) tl = sizeof cr_text - 1;
	memcpy(cr_file + n, cr_text, tl);
	n += tl;
	n += (size_t)snprintf((char *)cr_file + n, sizeof cr_file - n,
			      "\n--- last log lines ---\n");
	n += wiiu_crash_ring_snapshot((char *)cr_file + n, sizeof cr_file - n);
	FSFileHandle h = 0;
	FSOpenFileAsync(&cr_client, &cr_cmd, "/vol/external01/" WS_SD_DIR "/crash.txt",
			"w", &h, FS_ERROR_FLAG_NONE, cr_async_data());
	if (cr_wait(1500) == 0 && cr_async.status == FS_STATUS_OK && h) {
		FSWriteFileAsync(&cr_client, &cr_cmd, cr_file, (uint32_t)n, 1, h, 0,
				 FS_ERROR_FLAG_NONE, cr_async_data());
		cr_wait(3000);
		FSCloseFileAsync(&cr_client, &cr_cmd, h, FS_ERROR_FLAG_NONE,
				 cr_async_data());
		cr_wait(1500);
	}
	cr_busy = 0;
}
#define WIIU_DEFAULT_MAXSLICE 0
unsigned int wiiu_maxslice = WIIU_DEFAULT_MAXSLICE;
unsigned long long wiiu_gpu_us = 0;
unsigned long long wiiu_vout_us = 0;
unsigned long long wiiu_cpu_us = 0;
#include "wiiu_ctr.h"
ws_phset wiiu_ph;

extern "C" void wiiu_phs_tick(unsigned long long now);
unsigned long long wiiu_io_us  = 0;
unsigned long long wiiu_irq_us = 0;
unsigned long long wiiu_disp_us = 0;
unsigned long long wiiu_exc_us = 0;
unsigned long long wiiu_tick_us = 0;
unsigned long long wiiu_lace_us = 0;
unsigned long long wiiu_spuasync_us = 0;
volatile int wiiu_boot_stage = 0;
void wiiu_bstage(int n, const char *what)
{
	extern void wiiu_log_write_safe(const char *);
	char b[96];
	wiiu_boot_stage = n;
	snprintf(b, sizeof b, "[bs] %d %s\n", n, what);
	wiiu_log_write_safe(b);
	wiiu_log_send(b);
}
extern "C" unsigned long long wiiu_aud_cb_ticks[3];
extern "C" unsigned long long wiiu_aud_fed_bytes;
unsigned int wiiu_exc_n = 0;
unsigned int wiiu_gpusrd_n = 0;
unsigned int wiiu_gpurd_n = 0;
unsigned int wiiu_gpurd_flush_n = 0;
unsigned int wiiu_flush_n = 0;
unsigned long long wiiu_flush_us = 0;

extern "C" unsigned int wiiu_spu_fill_pct;
extern "C" unsigned int wiiu_spu_underrun_n, wiiu_spu_underrun_smp;
extern "C" unsigned int wiiu_spu_overflow_n, wiiu_spu_overflow_smp;
extern "C" void wiiu_audcap_dump(void);

extern "C" OSTime wiiu_tb_now(void) {
	u32 hi, lo, hi2;
	__asm__ volatile(
		"1:	mftbu	%0\n"
		"	mftbl	%1\n"
		"	mftbu	%2\n"
		"	cmpw	%0, %2\n"
		"	bne	1b\n"
		: "=r"(hi), "=r"(lo), "=r"(hi2));
	return ((OSTime)(u64)hi << 32) | (OSTime)lo;
}

static u64 wiiu_tb_clk(void) {
	static u64 c;
	if (!c) c = OSTimerClockSpeed;
	return c;
}
extern "C" u64 wiiu_tb_us(OSTime dt) {
	static u64 k;
	if (!k) k = (((u64)1 << 32) * 1000000ull) / wiiu_tb_clk();
	return (u64)(dt * k) >> 32;
}
extern "C" u64 wiiu_tb_ms(OSTime dt) {
	static u64 k;
	if (!k) k = (((u64)1 << 32) * 1000ull) / wiiu_tb_clk();
	return (u64)(dt * k) >> 32;
}
extern "C" OSTime wiiu_ms_ticks(u32 ms) {
	static u64 k;
	if (!k) k = (((u64)1 << 32) * wiiu_tb_clk()) / 1000ull;
	return (OSTime)((ms * k) >> 32);
}
int wiiu_nodirect = 0;
int wiiu_nortpromo = 0;
unsigned int wiiu_irq_fire[24];
static OSMutex     wiiu_log_mutex;
static int         wiiu_log_mutex_inited = 0;

const char *wiiu_get_sd_path(void) {
	return "fs:/vol/external01";
}

const char *wiiu_get_content_path(void) {
	return "fs:/vol/content";
}

static void wiiu_fs_init(void) {
	if (wiiu_fs_inited) return;
	wiiu_fs_inited = 1;
	WHBLogPrintf("[boot] fs: pre-FSInit\n");
	FSInit();
	WHBLogPrintf("[boot] fs: pre-FSAddClient\n");
	FSAddClient(&wiiu_fs_client, FS_ERROR_FLAG_ALL);
	WHBLogPrintf("[boot] fs: pre-FSInitCmdBlock\n");
	FSInitCmdBlock(&wiiu_fs_cmd);
	FSInitCmdBlock(&wiiu_fs_cmd_cpu);
	WHBLogPrintf("[boot] fs: init done\n");
}

static const char *wiiu_strip_fs(const char *path) {
	if (path && strncmp(path, "fs:", 3) == 0) return path + 3;
	return path;
}

static int wiiu_make_dir(const char *base) {
	char path[256];
	snprintf(path, sizeof(path), "%s/" WS_SD_DIR, wiiu_strip_fs(base));
	FSStatus rc = FSMakeDir(&wiiu_fs_client, &wiiu_fs_cmd_cpu, path, FS_ERROR_FLAG_ALL);
	return (rc >= 0 || rc == FS_STATUS_EXISTS);
}

static int wiiu_log_path(char *out, size_t outsz, const char *base) {
	return snprintf(out, outsz, "%s/" WS_SD_DIR "/wiistation.log", wiiu_strip_fs(base));
}

static FSFileHandle wiiu_log_h = 0;
static int wiiu_log_closed = 0;
static const char  *wiiu_log_base;
unsigned            wiiu_log_unflushed;

#define WIIU_LOGBUF_SZ 8192
static uint8_t *wiiu_log_buf = NULL;
size_t        wiiu_log_buf_len = 0;
unsigned int wiiu_fs_wr = 0, wiiu_fs_err = 0;
static FSStatus wiiu_fs_last_err = FS_STATUS_OK;
unsigned long long wiiu_log_fs_bytes = 0;
unsigned wiiu_log_fs_budget = 4u << 20;
static int wiiu_log_fs_spent = 0;
enum { WIIU_LEG_OSR = 0, WIIU_LEG_ECHO, WIIU_LEG_FS };
extern int wiiu_leg_dead[];
extern void wiiu_log_send(const char *);
extern volatile int wiiu_backgrounded;
unsigned wiiu_log_bg_dropped = 0;

static void wiiu_leg_account(int leg, OSTime dt);

static void wiiu_log_buf_drain(FSErrorFlag errs) {
	if (!wiiu_log_buf_len) return;
	if (wiiu_log_h) {
		FSStatus rc = FSWriteFile(&wiiu_fs_client, &wiiu_fs_cmd,
				wiiu_log_buf, wiiu_log_buf_len, 1, wiiu_log_h,
				0, errs);
		if (rc < 0) { wiiu_fs_err++; wiiu_fs_last_err = rc; }
		else { wiiu_fs_wr++; wiiu_log_fs_bytes += wiiu_log_buf_len; }
	}
	wiiu_log_buf_len = 0;
}

unsigned wiiu_log_flush_skip = 0;
unsigned wiiu_log_mtx_skip = 0;

extern "C" void wiiu_log_flush(void) {
	extern volatile int wiiu_exiting;
	if (wiiu_exiting) return;
	if (!wiiu_log_h || wiiu_backgrounded) return;
	if (!wiiu_log_mutex_inited) {
		OSInitMutex(&wiiu_log_mutex);
		wiiu_log_mutex_inited = 1;
	}
	if (!OSTryLockMutex(&wiiu_log_mutex)) { wiiu_log_flush_skip++; return; }
	OSTime _l0 = wiiu_tb_now();
	wiiu_log_buf_drain(FS_ERROR_FLAG_ALL);
	if (wiiu_log_unflushed) {
		FSStatus rc = FSFlushFile(&wiiu_fs_client, &wiiu_fs_cmd,
				wiiu_log_h, FS_ERROR_FLAG_ALL);
		if (rc < 0) { wiiu_fs_err++; wiiu_fs_last_err = rc; }
		wiiu_log_unflushed = 0;
	}
	OSUnlockMutex(&wiiu_log_mutex);
	wiiu_leg_account(2, wiiu_tb_now() - _l0);
}

extern volatile int wiiu_exiting;
extern "C" void wiiu_audio_silence(int resume);
extern "C" void wiiu_log_flush_safe(void) {
	if (wiiu_exiting) return;
	if (!wiiu_log_h || wiiu_backgrounded) return;
	if (!wiiu_log_mutex_inited ||
	    !OSTryLockMutex(&wiiu_log_mutex)) { wiiu_log_flush_skip++; return; }
	wiiu_log_buf_drain(FS_ERROR_FLAG_NONE);
	if (wiiu_log_unflushed) {
		FSFlushFile(&wiiu_fs_client, &wiiu_fs_cmd, wiiu_log_h,
			    FS_ERROR_FLAG_NONE);
		wiiu_log_unflushed = 0;
	}
	OSUnlockMutex(&wiiu_log_mutex);
}

extern "C" void wiiu_log_close_for_exit(void) {
	char m[112];
	if (!wiiu_fs_inited) return;
	if (!wiiu_log_mutex_inited) {
		OSInitMutex(&wiiu_log_mutex);
		wiiu_log_mutex_inited = 1;
	}
	OSTime t0 = OSGetSystemTime();
	unsigned ms = 0;
	while (!OSTryLockMutex(&wiiu_log_mutex)) {
		ms = (unsigned)OSTicksToMilliseconds(OSGetSystemTime() - t0);
		if (ms >= 1000) {
			snprintf(m, sizeof m, "[xr] sdlog close SKIPPED: log mutex "
				 "busy 1000 ms; left open: file=%d client=1\n",
				 wiiu_log_h != 0);
			wiiu_log_send(m);
			wiiu_log_send(m);
			return;
		}
		OSSleepTicks(OSMillisecondsToTicks(10));
	}
	wiiu_log_closed = 1;
	int had = wiiu_log_h != 0;
	FSStatus fl = 0, cl = 0, dc;
	if (wiiu_log_h) {
		wiiu_log_buf_drain(FS_ERROR_FLAG_NONE);
		fl = FSFlushFile(&wiiu_fs_client, &wiiu_fs_cmd, wiiu_log_h,
				 FS_ERROR_FLAG_NONE);
		cl = FSCloseFile(&wiiu_fs_client, &wiiu_fs_cmd, wiiu_log_h,
				 FS_ERROR_FLAG_NONE);
		wiiu_log_h = 0;
	}
	wiiu_log_unflushed = 0;
	dc = FSDelClient(&wiiu_fs_client, FS_ERROR_FLAG_NONE);
	wiiu_fs_inited = 0;
	OSUnlockMutex(&wiiu_log_mutex);
	snprintf(m, sizeof m, "[xr] sdlog closed file=%d flush=%d close=%d delclient=%d %ums\n",
		 had, (int)fl, (int)cl, (int)dc,
		 (unsigned)OSTicksToMilliseconds(OSGetSystemTime() - t0));
	wiiu_log_send(m);
	wiiu_log_send(m);
}

extern "C" void wiiu_wd_log(const char *msg);
extern "C" void wiiu_log_write_safe(const char *msg) { wiiu_crash_ring_add(msg); }
extern "C" void wiiu_crash_add(const char *msg);
extern "C" void wiiu_log_write_safe_crash(const char *msg) { wiiu_crash_add(msg); }

static void wiiu_log_write(const char *base, const char *msg) {
	if (wiiu_log_closed) return;
	if (wiiu_log_fs_spent ||
	    (wiiu_log_fs_budget && wiiu_log_fs_bytes >= wiiu_log_fs_budget)) {
		if (!wiiu_log_fs_spent) {
			wiiu_log_fs_spent = 1;
			wiiu_leg_dead[WIIU_LEG_FS] = 1;
			if (wiiu_log_echo && !wiiu_leg_dead[WIIU_LEG_ECHO])
				wiiu_log_send("[leg] fs budget spent — SD log closed\n");
		}
		return;
	}
	if (wiiu_backgrounded) {
		if (wiiu_log_h && base != wiiu_log_base) {
			wiiu_log_bg_dropped++;
			return;
		}
		if (!wiiu_log_h) return;
	} else if (wiiu_log_h && base != wiiu_log_base) {
		char path[256];
		wiiu_log_path(path, sizeof(path), base);
		FSFileHandle h;
		if (FSOpenFile(&wiiu_fs_client, &wiiu_fs_cmd, path, "a", &h, FS_ERROR_FLAG_ALL) >= 0 ||
		    FSOpenFile(&wiiu_fs_client, &wiiu_fs_cmd, path, "w", &h, FS_ERROR_FLAG_ALL) >= 0) {
			void *a = MEMAllocFromDefaultHeapEx(strlen(msg) + 1, 0x40);
			if (a) { memcpy(a, msg, strlen(msg) + 1);
				FSWriteFile(&wiiu_fs_client, &wiiu_fs_cmd, (uint8_t *)a, strlen(msg), 1, h, 0, FS_ERROR_FLAG_ALL);
				MEMFreeToDefaultHeap(a); }
			FSFlushFile(&wiiu_fs_client, &wiiu_fs_cmd, h, FS_ERROR_FLAG_ALL);
			FSCloseFile(&wiiu_fs_client, &wiiu_fs_cmd, h, FS_ERROR_FLAG_ALL);
		}
		return;
	}
	if (!wiiu_log_h) {
		char path[256];
		wiiu_log_path(path, sizeof(path), base);
		wiiu_make_dir(base);
		if (FSOpenFile(&wiiu_fs_client, &wiiu_fs_cmd, path, "a", &wiiu_log_h, FS_ERROR_FLAG_ALL) < 0)
			FSOpenFile(&wiiu_fs_client, &wiiu_fs_cmd, path, "w", &wiiu_log_h, FS_ERROR_FLAG_ALL);
		if (wiiu_log_h) wiiu_log_base = base;
	}
	if (!wiiu_log_h) return;
	size_t len = strlen(msg);
	if (!wiiu_log_buf)
		wiiu_log_buf = MEMAllocFromDefaultHeapEx(WIIU_LOGBUF_SZ, 0x40);
	if (wiiu_log_buf && len < WIIU_LOGBUF_SZ - 64) {
		if (wiiu_log_buf_len + len > WIIU_LOGBUF_SZ) {
			if (wiiu_backgrounded) { wiiu_log_bg_dropped++; return; }
			wiiu_log_buf_drain(FS_ERROR_FLAG_ALL);
		}
		memcpy(wiiu_log_buf + wiiu_log_buf_len, msg, len);
		wiiu_log_buf_len += len;
	} else {
		if (wiiu_backgrounded) { wiiu_log_bg_dropped++; return; }
		void *aligned = MEMAllocFromDefaultHeapEx(len + 1, 0x40);
		if (aligned) {
			memcpy(aligned, msg, len + 1);
			FSWriteFile(&wiiu_fs_client, &wiiu_fs_cmd, (uint8_t *)aligned, len, 1, wiiu_log_h, 0, FS_ERROR_FLAG_ALL);
			wiiu_log_fs_bytes += len;
			MEMFreeToDefaultHeap(aligned);
		}
	}
	wiiu_log_unflushed++;
	if (wiiu_log_unflushed >= 32)
		wiiu_log_flush();
}

extern "C" void wiiu_crash_sink_init(void);
void WiiU_LogInit(int enableFile) {
	if (!enableFile) return;

	wiiu_fs_init();
	WHBMountSdCard();
	wiiu_make_dir(wiiu_get_sd_path());
	wiiu_crash_sink_init();
}

static OSThread *wiiu_hb_threadp = NULL;
static OSThread *wiiu_main_thr = NULL;
extern "C" void wiiu_main_thr_set(void) { wiiu_main_thr = OSGetCurrentThread(); }
static OSThread *wiiu_rec_thr[2] = { NULL, NULL };
extern "C" void wiiu_rec_thr_set(unsigned int tid) {
	if (tid < 2) wiiu_rec_thr[tid] = OSGetCurrentThread();
}
extern "C" OSThread *wiiu_gx2w_thr(void);
extern "C" OSThread *wiiu_wd_thr(void);
extern OSThread wd_log_thread;
extern "C" const char *wiiu_thr_tag(OSThread *t) {
	if (t == wiiu_main_thr) return "main";
	if (t == wiiu_hb_threadp) return "hb";
	if (t == wiiu_rec_thr[0]) return "rec0";
	if (t == wiiu_rec_thr[1]) return "rec1";
	OSThread *w = wiiu_wd_thr();
	if (w && t == w) return "wd";
	OSThread *g = wiiu_gx2w_thr();
	if (g && t == g) return "gx2w";
	return "other";
}
volatile unsigned int wiiu_emu_alive = 0;
volatile unsigned int wiiu_emu_calls = 0;
static int wiiu_hb_off = 0; static int wiiu_hb_nofile = 0;
extern "C" int wiiu_hbpoll_disabled(void) { return wiiu_hb_nofile; }
static int wiiu_hb_nodeliver = 0;
volatile int wiiu_crashmenu = 0;
volatile int wiiu_exiting = 0;
extern volatile int wiiu_wd_exit;
extern "C" void __syscall_exit(int rc);

extern "C" void wiiu_mark(const char *tag) { (void)tag; }

unsigned long long wiiu_leg_us[3];
static unsigned int wiiu_leg_slow[3];
int wiiu_leg_dead[3];
static const char * const wiiu_leg_names[3] = { "osr", "echo", "fs" };

extern "C" void wiiu_wd_log(const char *msg);
static OSTime wiiu_leg_retry[3];
static int wiiu_leg_probed[3];
static int wiiu_leg_may(int leg)
{
	if (!wiiu_leg_dead[leg]) return 1;
	OSTime now = wiiu_tb_now();
	if (now < wiiu_leg_retry[leg]) return 0;
	wiiu_leg_retry[leg] = now + wiiu_ms_ticks(30000);
	wiiu_leg_probed[leg] = 1;
	return 1;
}
static void wiiu_leg_account(int leg, OSTime dt) {
	u64 us = wiiu_tb_us(dt);
	wiiu_leg_us[leg] += us;
	int probed = wiiu_leg_probed[leg];
	wiiu_leg_probed[leg] = 0;
	if (wiiu_leg_dead[leg] && probed && us <= 30000) {
		wiiu_leg_dead[leg] = 0;
		wiiu_leg_slow[leg] = 0;
		char lm[64];
		snprintf(lm, sizeof(lm), "[leg] %s re-armed\n",
			 wiiu_leg_names[leg]);
		if (wiiu_log_echo && !wiiu_leg_dead[WIIU_LEG_ECHO])
			wiiu_log_send(lm);
		wiiu_wd_log(lm);
	}
	static OSTime leg_t0;
	if (!leg_t0) leg_t0 = wiiu_tb_now();
	if (us > 30000 && wiiu_tb_us(wiiu_tb_now() - leg_t0) > 15000000) {
		wiiu_leg_slow[leg] += 2;
		if (wiiu_leg_slow[leg] >= 10 && !wiiu_leg_dead[leg]) {
			wiiu_leg_dead[leg] = 1;
			OSReport("[leg] %s exceeded 30ms x%u — disabled for session\n",
				 wiiu_leg_names[leg], wiiu_leg_slow[leg]);
			char lm[64];
			snprintf(lm, sizeof(lm), "[leg] %s disabled (slow)\n",
				 wiiu_leg_names[leg]);
			if (wiiu_log_echo && !wiiu_leg_dead[WIIU_LEG_ECHO])
				wiiu_log_send(lm);
			wiiu_wd_log(lm);
		}
	} else if (wiiu_leg_slow[leg])
		wiiu_leg_slow[leg]--;
}

void SysPrintf(const char *fmt, ...) {
	if (wiiu_exiting) return;
	va_list list;
	char msg[512];
	va_start(list, fmt);
	vsnprintf(msg, sizeof(msg), fmt, list);
	va_end(list);
	if (wiiu_noisy_line(msg)) return;
	wiiu_crash_ring_add(msg);
}

static int wiiu_sd_flag(const char *name) {
	if (!wiiu_opt_allowed(name)) return 0;
	if (!wiiu_fs_inited) return 0;
	char path[256];
	FSStat stat;
	int found = 0;
	if (!wiiu_log_mutex_inited) {
		OSInitMutex(&wiiu_log_mutex);
		wiiu_log_mutex_inited = 1;
	}
	if (!OSTryLockMutex(&wiiu_log_mutex)) return 0;
	snprintf(path, sizeof(path), "%s/" WS_SD_DIR "/%s",
		 wiiu_strip_fs(wiiu_get_sd_path()), name);
	if (FSGetStat(&wiiu_fs_client, &wiiu_fs_cmd, path, &stat,
		      FS_ERROR_FLAG_ALL) >= 0)
		found = 1;
	else {
		snprintf(path, sizeof(path), "%s/" WS_SD_DIR "/%s.txt",
			 wiiu_strip_fs(wiiu_get_sd_path()), name);
		found = FSGetStat(&wiiu_fs_client, &wiiu_fs_cmd, path, &stat,
				  FS_ERROR_FLAG_ALL) >= 0;
	}
	OSUnlockMutex(&wiiu_log_mutex);
	return found;
}

static int wiiu_sd_flag_num(const char *name, int *out);
extern "C" int wiiu_sd_flag_value(const char *name, int dflt)
{
	int v;
	if (!wiiu_opt_allowed(name)) return dflt;
	for (int i = 0; i < 50; i++) {
		if (wiiu_sd_flag_num(name, &v)) return v;
		OSSleepTicks(OSMillisecondsToTicks(1));
	}
	return dflt;
}

static int wiiu_sd_flag_num(const char *name, int *out) {
	if (!wiiu_opt_allowed(name)) return 0;
	if (!wiiu_fs_inited) return 0;
	char path[256];
	FSFileHandle h;
	char buf[64] __attribute__((aligned(64)));
	int found = 0;
	if (!wiiu_log_mutex_inited) {
		OSInitMutex(&wiiu_log_mutex);
		wiiu_log_mutex_inited = 1;
	}
	if (!OSTryLockMutex(&wiiu_log_mutex)) return 0;
	snprintf(path, sizeof(path), "%s/" WS_SD_DIR "/%s",
		 wiiu_strip_fs(wiiu_get_sd_path()), name);
	if (FSOpenFile(&wiiu_fs_client, &wiiu_fs_cmd, path, "r", &h,
		       FS_ERROR_FLAG_ALL) < 0) {
		snprintf(path, sizeof(path), "%s/" WS_SD_DIR "/%s.txt",
			 wiiu_strip_fs(wiiu_get_sd_path()), name);
		if (FSOpenFile(&wiiu_fs_client, &wiiu_fs_cmd, path, "r", &h,
			       FS_ERROR_FLAG_ALL) < 0)
			goto out;
	}
	{ FSStatus n = FSReadFile(&wiiu_fs_client, &wiiu_fs_cmd,
				 (uint8_t *)buf, 1, sizeof buf - 1, h,
				 0, FS_ERROR_FLAG_ALL);
	  if (n > 0) {
		buf[n] = 0;
		int v = atoi(buf);
		if (v > 0 || buf[0] == '0') { *out = v; found = 1; }
	  } }
	FSCloseFile(&wiiu_fs_client, &wiiu_fs_cmd, h,
		    FS_ERROR_FLAG_ALL);
out:	OSUnlockMutex(&wiiu_log_mutex);
	return found;
}

volatile unsigned wiiu_wd_post_seq = 0, wiiu_wd_drain_seq = 0;
static int          wiiu_wd_gen = 0;
volatile int wiiu_wd_log_ready = 0;
volatile int wiiu_wd_parked = 0;
volatile int wiiu_wd_helper_parked = 0;
volatile int wiiu_logwr_parked = 0;
volatile int    wiiu_wd_park_scan_done = 0;
volatile OSTime wiiu_wd_park_tmp_ticks = 0;
OSThread *wiiu_logwr_thr(void) { return NULL; }
extern "C" void wiiu_wd_log_start(void) {}
extern "C" void wiiu_wd_log(const char *msg) { wiiu_crash_ring_add(msg); }
extern "C" void wiiu_wd_log_respawn(void) {}
extern "C" void wiiu_wd_park_scan_request(void) {}
extern "C" void wiiu_wd_post_state(const char *tag) { (void)tag; }
extern "C" int wiiu_log_write_try(const char *msg) { (void)msg; return 0; }

int wiiu_load_bios(const char *base, const char *name, void *dest, size_t size) {
	char path[256];
	snprintf(path, sizeof(path), "%s/" WS_SD_DIR "/bios/%s", wiiu_strip_fs(base), name);

	FSStat stat;
	FSStatus rc = FSGetStat(&wiiu_fs_client, &wiiu_fs_cmd_cpu, path, &stat, FS_ERROR_FLAG_ALL);
	if (rc < 0 || (uint32_t)stat.size != (uint32_t)size) return 0;

	FSFileHandle h;
	rc = FSOpenFile(&wiiu_fs_client, &wiiu_fs_cmd_cpu, path, "r", &h, FS_ERROR_FLAG_ALL);
	if (rc < 0) return 0;

	uint32_t remaining = (uint32_t)size;
	uint8_t *p = (uint8_t *)dest;
	while (remaining > 0) {
		uint32_t chunk = remaining > 0x10000 ? 0x10000 : remaining;
		rc = FSReadFile(&wiiu_fs_client, &wiiu_fs_cmd_cpu, p, chunk, 1, h, 0, FS_ERROR_FLAG_ALL);
		if (rc != 1) {
			FSCloseFile(&wiiu_fs_client, &wiiu_fs_cmd_cpu, h, FS_ERROR_FLAG_ALL);
			return 0;
		}
		p += chunk;
		remaining -= chunk;
	}

	FSCloseFile(&wiiu_fs_client, &wiiu_fs_cmd_cpu, h, FS_ERROR_FLAG_ALL);
	return 1;
}

void SysMessage(char *fmt, ...) {
	(void)fmt;
}

extern "C" void __assert_func(const char *file, int line,
			      const char *func, const char *expr) {
	SysPrintf("[WiiStation] ASSERT FAILED %s:%d %s: %s\n",
		  file ? file : "?", line, func ? func : "?", expr ? expr : "?");
	wiiu_log_flush();
	abort();
}
extern "C" void wiiu_exit_hook(void) {
	wiiu_exiting = 1;
	SysPrintf("[WiiStation] exit() called\n");
	wiiu_log_flush_safe();
}
__attribute__((constructor))
static void wiiu_register_exit_hook(void) {
	atexit(wiiu_exit_hook);
}

extern "C" __attribute__((noreturn)) void abort(void) {
	wiiu_exiting = 1;
	SysPrintf("[WiiStation] abort() LR=%p\n", __builtin_return_address(0));
	wiiu_log_flush_safe();
	__builtin_trap();
	__builtin_unreachable();
}
extern "C" void SDL_CloseAudio(void);
static void wiiu_audio_close_for_exit(void) { SDL_CloseAudio(); }
extern "C" void OSBlockThreadsOnExit(void);

static void wiiu_xq(const char *m) { wiiu_log_send(m); wiiu_log_send(m); }

extern "C" __attribute__((noreturn)) void _exit(int code) {
	static volatile uint32_t exit_owner = 0;
	if (!OSCompareAndSwapAtomic(&exit_owner, 0, 1)) {
		wiiu_xq("[xq] _exit re-enter — parked\n");
		for (;;) OSSleepTicks(OSMillisecondsToTicks(50));
	}
	{
	  extern OSThread *wiiu_wd_thr(void);
	  OSThread *ct = OSGetCurrentThread();
	  const char *tn = OSGetThreadName(ct);
	  char xm[96];
	  snprintf(xm, sizeof xm, "[xq] _exit enter by=%s thr=%s code=%d\n",
		   ct == wiiu_wd_thr() ? "wd" : "app", tn ? tn : "?", code);
	  wiiu_xq(xm); }
	{ extern OSThread *wiiu_wd_thr(void);
	  if (OSGetCurrentThread() == wiiu_wd_thr() && !wiiu_exiting)
		wiiu_crash_commit("watchdog: forced exit after a hang"); }
	wiiu_exiting = 1;
	extern volatile int wiiu_os_quit;
	if (!wiiu_os_quit) {
		SysPrintf("[WiiStation] _exit(%d) LR=%p\n", code, __builtin_return_address(0));
		wiiu_log_flush_safe();
		wiiu_xq("[xq] flushed\n");
	}
	wiiu_log_write_safe("[xq] await fs-park\n");
	wiiu_trace_ring_dump("exit");
	wiiu_wd_exit = 1;
	{ extern OSThread *wiiu_wd_thr(void);
	  if (OSGetCurrentThread() == wiiu_wd_thr()) wiiu_wd_parked = 1; }
	if (!wiiu_wd_log_ready) wiiu_wd_helper_parked = 1;
	{ extern volatile int wiiu_gx2w_parked;
	  extern OSThread *wiiu_gx2w_thr(void);
	  extern volatile int wiiu_logwr_parked;
	  extern OSThread *wiiu_logwr_thr(void);
	  OSTime _t0 = OSGetSystemTime();
	  unsigned waited = 0, last_pm = 0;
	  while ((!wiiu_wd_helper_parked ||
		  (wiiu_gx2w_thr() && !wiiu_gx2w_parked) ||
		  (wiiu_logwr_thr() && !wiiu_logwr_parked)) &&
		 (waited = OSTicksToMilliseconds(OSGetSystemTime() - _t0)) < 5000) {
		if (waited - last_pm >= 500) {
			last_pm = waited;
			char pm[80];
			snprintf(pm, sizeof pm,
				 "[xq] park-wait hp=%d g2=%d lw=%d %ums\n",
				 (int)wiiu_wd_helper_parked,
				 wiiu_gx2w_thr() ? (int)wiiu_gx2w_parked : -1,
				 wiiu_logwr_thr() ? (int)wiiu_logwr_parked : -1,
				 waited);
			wiiu_log_send(pm);
		}
		OSSleepTicks(OSMillisecondsToTicks(10));
	  }
	  wiiu_xq("[xq] park-loop done\n");
	  { char xm[128];
	    snprintf(xm, sizeof xm,
		     "[xq] fs-park wd=%d hp=%d g2=%d lw=%d gen=%d %ums\n",
		     (int)wiiu_wd_parked, (int)wiiu_wd_helper_parked,
		     wiiu_gx2w_thr() ? (int)wiiu_gx2w_parked : -1,
		     wiiu_logwr_thr() ? (int)wiiu_logwr_parked : -1,
		     wiiu_wd_gen, waited);
	    wiiu_log_send(xm); wiiu_log_send(xm);
	    wiiu_log_write_safe(xm); } }
	wiiu_log_send("[xq] audio enter\n");
	wiiu_audio_close_for_exit();
	wiiu_xq("[xq] audio closed\n");
	if (!wiiu_os_quit) {
		wiiu_xq("[xq] fsd enter\n");
		if (wiiu_log_h) {
			FSCloseFile(&wiiu_fs_client, &wiiu_fs_cmd,
				    wiiu_log_h, FS_ERROR_FLAG_NONE);
			wiiu_log_h = 0;
		}
		wiiu_xq("[xq] fsd main-h\n");
		wiiu_crash_sink_close();
		wiiu_xq("[xq] fsd wd-cli\n");
		if (wiiu_fs_inited)
			FSDelClient(&wiiu_fs_client, FS_ERROR_FLAG_NONE);
		wiiu_xq("[xq] fsd done\n");
	}
	wiiu_xq("[xq] net down\n");
	OSBlockThreadsOnExit();
	__syscall_exit(code);
	__builtin_unreachable();
}

void SysRunGui(void) {}
void SysCloseLibrary(void *lib) { (void)lib; }
char *SysLibError(void) { return NULL; }

extern "C" {
void plugin_call_rearmed_cbs(unsigned long autoDwActFixes, int cfgUseDithering);
void SetIsoFile(const char *filename);
int wiiu_frame_count(void);
void wiiu_rt_set(int v);
extern char CdromId[10];
extern char CdromLabel[33];
void LidInterrupt(void);
void SetCdOpenCaseTime(s64 time);
}
#include "../../cdriso.h"

static int wiiu_has_ext(const char *name, const char **exts) {
	size_t len = strlen(name);
	for (int i = 0; exts[i]; i++) {
		size_t elen = strlen(exts[i]);
		if (len > elen && strcmp(name + len - elen, exts[i]) == 0)
			return 1;
	}
	return 0;
}

static int wiiu_scan_dir_for_ext(const char *dir, const char **exts, char *out_path) {
	DIR *d = opendir(dir);
	if (!d) return 0;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL) {
		if (ent->d_name[0] == '.') continue;
		if (wiiu_has_ext(ent->d_name, exts)) {
			snprintf(out_path, FILE_BROWSER_MAX_PATH_LEN, "%s/%s", dir, ent->d_name);
			closedir(d);
			return 1;
		}
	}
	closedir(d);
	return 0;
}

static int wiiu_find_ext(const char *dir, const char **exts, char *out_path) {
	if (wiiu_scan_dir_for_ext(dir, exts, out_path))
		return 1;

	DIR *d = opendir(dir);
	if (!d) return 0;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL) {
		if (ent->d_name[0] == '.') continue;
		char subdir[FILE_BROWSER_MAX_PATH_LEN];
		snprintf(subdir, sizeof(subdir), "%s/%s", dir, ent->d_name);
		struct stat st;
		if (stat(subdir, &st) == 0 && S_ISDIR(st.st_mode)) {
			if (wiiu_scan_dir_for_ext(subdir, exts, out_path)) {
				closedir(d);
				return 1;
			}
		}
	}
	closedir(d);
	return 0;
}

#define WIIU_MAX_DISCS 8
static char wiiu_disc_list[WIIU_MAX_DISCS][FILE_BROWSER_MAX_PATH_LEN];
static int  wiiu_disc_count;
static int  wiiu_disc_index;

static void wiiu_disc_set_single(const char *path) {
	wiiu_disc_count = 1;
	wiiu_disc_index = 0;
	strncpy(wiiu_disc_list[0], path, FILE_BROWSER_MAX_PATH_LEN - 1);
	wiiu_disc_list[0][FILE_BROWSER_MAX_PATH_LEN - 1] = '\0';
}

static int wiiu_load_m3u(const char *m3u_path) {
	FILE *f = fopen(m3u_path, "r");
	if (!f) return 0;

	char dir[FILE_BROWSER_MAX_PATH_LEN];
	strncpy(dir, m3u_path, sizeof(dir) - 1);
	dir[sizeof(dir) - 1] = '\0';
	char *sl = strrchr(dir, '/');
	if (sl) *sl = '\0'; else dir[0] = '\0';

	char line[FILE_BROWSER_MAX_PATH_LEN];
	wiiu_disc_count = 0;
	while (fgets(line, sizeof(line), f) && wiiu_disc_count < WIIU_MAX_DISCS) {
		char *s = line;
		while (*s == ' ' || *s == '\t') s++;
		size_t n = strlen(s);
		while (n && (s[n-1]=='\n' || s[n-1]=='\r' || s[n-1]==' ' || s[n-1]=='\t'))
			s[--n] = '\0';
		if (!n || s[0] == '#') continue;
		char *dst = wiiu_disc_list[wiiu_disc_count];
		if (s[0] == '/' || !strncmp(s, "fs:", 3))
			snprintf(dst, FILE_BROWSER_MAX_PATH_LEN, "%s", s);
		else
			snprintf(dst, FILE_BROWSER_MAX_PATH_LEN, "%s/%s", dir, s);
		SysPrintf("[WiiStation] m3u disc %d: %s\n", wiiu_disc_count + 1, dst);
		wiiu_disc_count++;
	}
	fclose(f);
	wiiu_disc_index = 0;
	if (wiiu_disc_count) SetIsoFile(wiiu_disc_list[0]);
	return wiiu_disc_count;
}

static int wiiu_scan_for_game(const char *dir);

static int wiiu_apply_game_path(const char *path) {
	struct stat st;
	if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
		SysPrintf("[WiiStation] game dir: %s\n", path);
		return wiiu_scan_for_game(path);
	}
	static const char *m3u_exts[] = { ".m3u", ".M3U", NULL };
	if (wiiu_has_ext(path, m3u_exts) && wiiu_load_m3u(path) > 0) {
		SysPrintf("[WiiStation] game m3u: %s (%d discs)\n", path, wiiu_disc_count);
		return 1;
	}
	if (stat(path, &st) == 0) {
		wiiu_disc_set_single(path);
		SetIsoFile(path);
		SysPrintf("[WiiStation] game file: %s\n", path);
		return 1;
	}
	SysPrintf("[WiiStation] game path not found: %s\n", path);
	return 0;
}

static int wiiu_select_game(void) {
	char line[FILE_BROWSER_MAX_PATH_LEN], path[FILE_BROWSER_MAX_PATH_LEN];
	FILE *f = fopen(WS_SD_ROOT "/game.txt", "r");
	if (!f) return 0;
	if (!fgets(line, sizeof(line), f)) { fclose(f); return 0; }
	fclose(f);
	char *s = line;
	while (*s == ' ' || *s == '\t') s++;
	size_t n = strlen(s);
	while (n && (s[n-1]=='\n' || s[n-1]=='\r' || s[n-1]==' ' || s[n-1]=='\t'))
		s[--n] = '\0';
	if (!n || s[0] == '#') return 0;

	if (s[0] == '/' || !strncmp(s, "fs:", 3))
		snprintf(path, sizeof(path), "%s", s);
	else
		snprintf(path, sizeof(path), WS_SD_ROOT "/%s", s);

	if (!wiiu_apply_game_path(path)) {
		SysPrintf("[WiiStation] game.txt selection failed, falling back: %s\n", path);
		return 0;
	}
	return 1;
}

static int wiiu_scan_for_game(const char *dir) {
	static const char *m3u_exts[] = { ".m3u", ".M3U", NULL };
	static const char *cue_exts[] = { ".cue", ".CUE", NULL };
	static const char *raw_exts[] = { ".bin", ".BIN", ".iso", ".ISO",
		".img", ".IMG", ".pbp", ".PBP", ".chd", ".CHD", NULL };
	const char **passes[] = { cue_exts, raw_exts, NULL };
	char found[FILE_BROWSER_MAX_PATH_LEN];

	if (wiiu_find_ext(dir, m3u_exts, found) && wiiu_load_m3u(found) > 0) {
		SysPrintf("[WiiStation] multi-disc set via %s (%d discs, booting disc 1)\n",
			  found, wiiu_disc_count);
		return 1;
	}

	for (int p = 0; passes[p]; p++) {
		if (wiiu_find_ext(dir, passes[p], found)) {
			wiiu_disc_set_single(found);
			SetIsoFile(found);
			SysPrintf("[WiiStation] found game: %s\n", found);
			return 1;
		}
	}
	return 0;
}

extern "C" const char *wiiu_pick_game_cpumode(void) {
	static const char *m3u_exts[] = { ".m3u", ".M3U", NULL };
	static const char *cue_exts[] = { ".cue", ".CUE", NULL };
	static const char *raw_exts[] = { ".bin", ".BIN", ".iso", ".ISO",
		".img", ".IMG", ".pbp", ".PBP", ".chd", ".CHD", NULL };
	const char **passes[] = { cue_exts, raw_exts, NULL };
	static char found[FILE_BROWSER_MAX_PATH_LEN];
	static char cpath[FILE_BROWSER_MAX_PATH_LEN];
	static char mode[32];
	const char *base = WS_SD_ROOT "/games";

	found[0] = 0;
	{
		char line[FILE_BROWSER_MAX_PATH_LEN];
		FILE *gf = fopen(WS_SD_ROOT "/game.txt", "r");
		if (gf && fgets(line, sizeof(line), gf)) {
			char *s = line;
			while (*s == ' ' || *s == '\t') s++;
			size_t n = strlen(s);
			while (n && (s[n-1]=='\n' || s[n-1]=='\r' ||
				     s[n-1]==' ' || s[n-1]=='\t'))
				s[--n] = '\0';
			if (n && s[0] != '#') {
				char path[FILE_BROWSER_MAX_PATH_LEN];
				if (s[0] == '/' || !strncmp(s, "fs:", 3))
					snprintf(path, sizeof(path), "%s", s);
				else
					snprintf(path, sizeof(path),
						WS_SD_ROOT "/%s", s);
				struct stat st;
				if (stat(path, &st) == 0) {
					if (S_ISDIR(st.st_mode))
						snprintf(found, sizeof(found),
							"%s/game.txt", path);
					else
						snprintf(found, sizeof(found),
							"%s", path);
				}
			}
		}
		if (gf) fclose(gf);
	}
	if (!found[0]) {
		if (!wiiu_find_ext(base, m3u_exts, found)) {
			found[0] = 0;
			for (int p = 0; passes[p] && !found[0]; p++)
				wiiu_find_ext(base, passes[p], found);
		}
	}
	if (!found[0])
		return NULL;

	strncpy(cpath, found, sizeof(cpath) - 1);
	cpath[sizeof(cpath) - 1] = 0;
	char *sl = strrchr(cpath, '/');
	if (!sl)
		return NULL;
	strcpy(sl, "/cpumode.txt");
	FILE *f = fopen(cpath, "r");
	if (!f)
		return NULL;
	mode[0] = 0;
	if (fscanf(f, "%31s", mode) != 1)
		mode[0] = 0;
	fclose(f);
	return mode[0] ? mode : NULL;
}

extern "C" int wiiu_lightrec_get_interp(void);

extern "C" int wiiu_running_cpu_mode(void) {
	if (Config.Cpu == DYNACORE_INTERPRETER) return 2;
	return wiiu_lightrec_get_interp() ? 1 : 0;
}

extern "C" char *wiiu_iso_name(void) {
	return wiiu_disc_count ? wiiu_disc_list[wiiu_disc_index]
	                       : (char *)"";
}

extern "C" int wiiu_game_file_present(const char *name) {
	static char cpath[FILE_BROWSER_MAX_PATH_LEN];
	if (!wiiu_disc_count || !wiiu_disc_list[wiiu_disc_index][0])
		return 0;
	strncpy(cpath, wiiu_disc_list[wiiu_disc_index], sizeof(cpath) - 1);
	cpath[sizeof(cpath) - 1] = 0;
	char *sl = strrchr(cpath, '/');
	if (!sl)
		return 0;
	snprintf(sl + 1, sizeof(cpath) - (sl + 1 - cpath), "%s", name);
	FILE *f = fopen(cpath, "r");
	if (!f)
		return 0;
	fclose(f);
	return 1;
}

static void wiiu_cd_swap_to(const char *path) {
	SysPrintf("[swap] inserting: %s\n", path);
	if (CDR_close) CDR_close();
	SetIsoFile(path);
	CdromId[0] = '\0';
	CdromLabel[0] = '\0';
	if (CDR_open && CDR_open() < 0) {
		SysPrintf("[swap] CDR_open failed for %s\n", path);
		return;
	}
	SetCdOpenCaseTime(time(NULL) + 2);
	LidInterrupt();
}

static void wiiu_cd_swap_next(void) {
	if (wiiu_disc_count < 2) {
		return;
	}
	wiiu_audio_silence(1);
	wiiu_disc_index = (wiiu_disc_index + 1) % wiiu_disc_count;
	SysPrintf("[swap] -> disc %d/%d\n", wiiu_disc_index + 1, wiiu_disc_count);
	wiiu_cd_swap_to(wiiu_disc_list[wiiu_disc_index]);
}

extern "C" int  wiiu_menu_disc_count(void) { return wiiu_disc_count; }
extern "C" int  wiiu_menu_disc_index(void) { return wiiu_disc_index; }
extern "C" void wiiu_menu_swap_next(void)  {
	if (wiiu_disc_count > 1) wiiu_cd_swap_next();
}

static int wiiu_mcd_loaded;
static void wiiu_load_memory_cards(void);

#define WIIU_MAX_GAMES 2048
static char (*s_games_rel)[FILE_BROWSER_MAX_PATH_LEN];
static char (*s_games_disp)[80];
static int  *s_games_ord;
static unsigned char *s_games_done;
static int  s_games_cap;
static int  s_games_n;
static int  s_games_total;
static int  s_games_cur = -1;

static const char *s_game_img_exts[] = {
	".m3u", ".M3U", ".cue", ".CUE", ".bin", ".BIN",
	".iso", ".ISO", ".img", ".IMG", ".pbp", ".PBP", ".chd", ".CHD", NULL
};

static void wiiu_games_basename(const char *name, char *out, size_t olen) {
	const char *dot = strrchr(name, '.');
	size_t n = (dot && dot != name) ? (size_t)(dot - name) : strlen(name);
	if (n >= olen) n = olen - 1;
	memcpy(out, name, n);
	out[n] = 0;
}

static int wiiu_games_pick_img(const char *dir, const char **m3u, const char **cue,
                               const char **raw, char *out) {
	char best[FILE_BROWSER_MAX_PATH_LEN];
	int rank = 0;
	DIR *d = opendir(dir);
	if (!d) return 0;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && rank < 3) {
		if (ent->d_name[0] == '.') continue;
		int r = wiiu_has_ext(ent->d_name, m3u) ? 3 :
		        wiiu_has_ext(ent->d_name, cue) ? 2 :
		        wiiu_has_ext(ent->d_name, raw) ? 1 : 0;
		if (r > rank) {
			rank = r;
			snprintf(best, sizeof best, "%s/%s", dir, ent->d_name);
		}
	}
	closedir(d);
	if (rank) snprintf(out, FILE_BROWSER_MAX_PATH_LEN, "%s", best);
	return rank;
}

static int wiiu_games_grow(void) {
	int cap = s_games_cap ? s_games_cap * 2 : 64;
	if (cap > WIIU_MAX_GAMES) cap = WIIU_MAX_GAMES;
	if (cap <= s_games_cap) return 0;
	void *r = realloc(s_games_rel, (size_t)cap * sizeof(s_games_rel[0]));
	if (!r) return 0;
	s_games_rel = (char (*)[FILE_BROWSER_MAX_PATH_LEN])r;
	void *d = realloc(s_games_disp, (size_t)cap * sizeof(s_games_disp[0]));
	if (!d) return 0;
	s_games_disp = (char (*)[80])d;
	void *o = realloc(s_games_ord, (size_t)cap * sizeof(int));
	if (!o) return 0;
	s_games_ord = (int *)o;
	void *f = realloc(s_games_done, (size_t)cap);
	if (!f) return 0;
	s_games_done = (unsigned char *)f;
	s_games_cap = cap;
	return 1;
}

static int wiiu_games_cmp(const void *a, const void *b) {
	int x = *(const int *)a, y = *(const int *)b;
	int c = strncasecmp(s_games_disp[x], s_games_disp[y], sizeof(s_games_disp[0]));
	return c ? c : strcmp(s_games_rel[x], s_games_rel[y]);
}

static void wiiu_games_sort(void) {
	static char tr[FILE_BROWSER_MAX_PATH_LEN], tp[80];
	for (int i = 0; i < s_games_n; i++) { s_games_ord[i] = i; s_games_done[i] = 0; }
	qsort(s_games_ord, s_games_n, sizeof(int), wiiu_games_cmp);
	for (int i = 0; i < s_games_n; i++) {
		if (s_games_done[i] || s_games_ord[i] == i) { s_games_done[i] = 1; continue; }
		memcpy(tr, s_games_rel[i], sizeof tr);
		memcpy(tp, s_games_disp[i], sizeof tp);
		int j = i;
		for (;;) {
			int k = s_games_ord[j];
			s_games_done[j] = 1;
			if (k == i) {
				memcpy(s_games_rel[j], tr, sizeof tr);
				memcpy(s_games_disp[j], tp, sizeof tp);
				break;
			}
			memcpy(s_games_rel[j], s_games_rel[k], sizeof tr);
			memcpy(s_games_disp[j], s_games_disp[k], sizeof tp);
			j = k;
		}
	}
}

extern "C" int wiiu_games_scan(void) {
	const char *base = WS_SD_ROOT "/games";
	static const char *m3u_exts[] = { ".m3u", ".M3U", NULL };
	static const char *cue_exts[] = { ".cue", ".CUE", NULL };
	static const char *raw_exts[] = { ".bin", ".BIN", ".iso", ".ISO",
		".img", ".IMG", ".pbp", ".PBP", ".chd", ".CHD", NULL };
	s_games_n = 0;
	s_games_total = 0;

	DIR *d = opendir(base);
	if (d) {
		struct dirent *ent;
		while ((ent = readdir(d)) != NULL) {
			if (ent->d_name[0] == '.') continue;
			if (s_games_n >= s_games_cap && !wiiu_games_grow()) { s_games_total++; continue; }
			char abs[FILE_BROWSER_MAX_PATH_LEN];
			snprintf(abs, sizeof(abs), "%s/%s", base, ent->d_name);
			struct stat st;
			if (stat(abs, &st)) continue;
			char *rel = s_games_rel[s_games_n];
			char *dsp = s_games_disp[s_games_n];
			if (S_ISDIR(st.st_mode)) {
				snprintf(rel, FILE_BROWSER_MAX_PATH_LEN,
					 "games/%s", ent->d_name);
				snprintf(dsp, 80, "%s", ent->d_name);
			} else if (wiiu_has_ext(ent->d_name, s_game_img_exts)) {
				snprintf(rel, FILE_BROWSER_MAX_PATH_LEN,
					 "games/%s", ent->d_name);
				wiiu_games_basename(ent->d_name, dsp, 80);
			} else continue;
			s_games_n++;
			s_games_total++;
		}
		closedir(d);
	}

	wiiu_games_sort();

	s_games_cur = -1;
	const char *iso = wiiu_iso_name();
	char last[FILE_BROWSER_MAX_PATH_LEN];
	if (!iso[0]) {
		FILE *gf = fopen(WS_SD_ROOT "/game.txt", "r");
		char line[FILE_BROWSER_MAX_PATH_LEN] = "";
		if (gf) { if (!fgets(line, sizeof(line), gf)) line[0] = 0; fclose(gf); }
		char *g = line;
		while (*g == ' ' || *g == '\t') g++;
		size_t gn = strlen(g);
		while (gn && (g[gn-1] == '\n' || g[gn-1] == '\r' || g[gn-1] == ' ' || g[gn-1] == '\t' || g[gn-1] == '/'))
			g[--gn] = 0;
		if (gn && g[0] != '#') {
			if (g[0] == '/' || !strncmp(g, "fs:", 3)) snprintf(last, sizeof(last), "%s", g);
			else snprintf(last, sizeof(last), WS_SD_ROOT "/%s", g);
			iso = last;
		}
	}
	for (int i = 0; i < s_games_n; i++) {
		char abs[FILE_BROWSER_MAX_PATH_LEN];
		snprintf(abs, sizeof(abs),
			 WS_SD_ROOT "/%s", s_games_rel[i]);
		size_t al = strlen(abs);
		if (!strncmp(iso, abs, al) && (iso[al] == '/' || !iso[al])) {
			s_games_cur = i;
			break;
		}
	}
	return s_games_n;
}

extern "C" int  wiiu_games_count(void)   { return s_games_n; }
extern "C" int  wiiu_games_total(void)   { return s_games_total; }
extern "C" int  wiiu_games_current(void) { return s_games_cur; }
extern "C" const char *wiiu_games_name(int i) {
	return (i >= 0 && i < s_games_n) ? s_games_disp[i] : "";
}

extern "C" int LoadCdrom();
extern "C" volatile int wiiu_exit_menu_req;
extern "C" int wiiu_psx_boot_reset(const char *why)
{
	psxReset();
	if (Config.HLE != BIOS_HLE)
		return 0;
	int rc = LoadCdrom();
	SysPrintf("[BOOT] no BIOS: HLE kernel, LoadCdrom %s rc=%d (%s)\n",
		  CdromId[0] ? CdromId : "(no serial)", rc, why);
	if (rc != 0) {
		SysPrintf("[BOOT] no BIOS: the disc's program could not be loaded: "
			  "exiting to the Wii U menu (put a BIOS file in "
			  WS_SD_DIR "/bios/ or use another disc image)\n");
		wiiu_exit_menu_req = 1;
		return -1;
	}
	return 0;
}

extern "C" int wiiu_game_boot_rel(const char *rel) {
	char path[FILE_BROWSER_MAX_PATH_LEN];
	if (!rel || !*rel) return 0;
	if (rel[0] == '/' || !strncmp(rel, "fs:", 3))
		snprintf(path, sizeof(path), "%s", rel);
	else
		snprintf(path, sizeof(path),
			 WS_SD_ROOT "/%s", rel);

	{	extern char mcd1Written, mcd2Written;
		extern int SaveMcdByNum(int);
		if (wiiu_mcd_loaded && mcd1Written) { mcd1Written = 0; SaveMcdByNum(1); }
		if (wiiu_mcd_loaded && mcd2Written) { mcd2Written = 0; SaveMcdByNum(2); }
	}

	static char old_list[WIIU_MAX_DISCS][FILE_BROWSER_MAX_PATH_LEN];
	int old_n = wiiu_disc_count, old_i = wiiu_disc_index;
	memcpy(old_list, wiiu_disc_list, sizeof(old_list));
	char old_iso[FILE_BROWSER_MAX_PATH_LEN];
	strncpy(old_iso, wiiu_iso_name(), sizeof(old_iso) - 1);
	old_iso[sizeof(old_iso) - 1] = 0;

	SysPrintf("[gamesel] stage0 %s\n", path);
	wiiu_log_write_safe("[gs0] boot_rel enter\n");
	if (CDR_close) CDR_close();
	wiiu_log_write_safe("[gs1] cdr closed\n");
	int ok = wiiu_apply_game_path(path);
	if (ok && (!CDR_open || CDR_open() < 0)) ok = 0;
	if (!ok) {
		memcpy(wiiu_disc_list, old_list, sizeof(old_list));
		wiiu_disc_count = old_n;
		wiiu_disc_index = old_i;
		SetIsoFile(old_iso);
		if (CDR_open) CDR_open();
		SysPrintf("[gamesel] load failed, restored %s\n", old_iso);
		return 0;
	}

	extern int CheckCdrom(void);
	CheckCdrom();
	wiiu_mcd_loaded = 0;
	if (CdromId[0]) wiiu_load_memory_cards();

	SysPrintf("[gamesel] booting %s (id=%s, %d disc%s)\n", path,
		  CdromId, wiiu_disc_count, wiiu_disc_count > 1 ? "s" : "");
	wiiu_log_write_safe("[gs2] pre-psxReset\n");
	wiiu_audio_silence(1);
	{ extern int wiiu_gx2w_pending(void);
	  extern void wiiu_gx2w_drain(void);
	  if (wiiu_gx2w_pending()) wiiu_gx2w_drain(); }
	int br = wiiu_psx_boot_reset("game change");
	wiiu_log_write_safe("[gs3] post-psxReset\n");
	if (br != 0)
		return 0;
	if (rel[0] != '/' && strncmp(rel, "fs:", 3)) {
		wiiu_log_write_safe("[gs4] persist begin\n");
		FILE *gf = fopen(WS_SD_ROOT "/game.txt", "w");
		if (gf) { fprintf(gf, "%s\n", rel); fclose(gf); }
		wiiu_log_write_safe(gf ? "[gs5] persist done\n"
				       : "[gs5] persist done (fopen failed)\n");
	}
	return 1;
}

static volatile int s_boot_pending = -1;

extern "C" int wiiu_menu_game_boot(int idx) {
	if (idx < 0 || idx >= s_games_n) return 0;
	s_boot_pending = idx;
	return 1;
}

extern "C" {
extern long (*SPU_init)(void);
extern long (*SPU_open)(void);
extern void (*SPU_registerCallback)(void (*)(int));
extern void (*SPU_registerScheduleCb)(void (*)(unsigned int));
void SPUirq(int);
void SPUschedule(unsigned int);
}

int SysInit(void) {
	int ret;

	wiiu_bstage(31, "psxInit>");
	ret = psxInit();
	wiiu_bstage(32, "psxInit<");
	if (ret != 0)
		return ret;

	if (gpuPtr) {
		ret = gpuPtr->init();
		if (ret != 0)
			return ret;

		plugin_call_rearmed_cbs(0, 0);

		ret = gpuPtr->open();
		wiiu_bstage(33, "gpu open<");
		if (ret != 0)
			return ret;
	}

	cdrIsoInit();
	wiiu_bstage(34, "cdrIsoInit<");

	wiiu_bstage(35, "select_game>");
	if (!wiiu_select_game() &&
	    !wiiu_scan_for_game(WS_SD_ROOT "/games")) {
		SysPrintf("[WiiStation] no game found on SD card\n");
		extern char CdromId[10];
		if (!CdromId[0]) strcpy(CdromId, "SLUS00421");
		wiiu_load_memory_cards();
		wiiu_bstage(36, "mcd<");
	} else {
		ret = CDR_init();
		if (ret < 0) SysPrintf("[WiiStation] CDR_init error: %d\n", ret);
		ret = CDR_open();
		wiiu_bstage(37, "CDR_open<");
		if (ret < 0) SysPrintf("[WiiStation] CDR_open error: %d\n", ret);
		else ((void)0);

		extern int CheckCdrom(void);
		ret = CheckCdrom();
		wiiu_bstage(38, "CheckCdrom<");
		SysPrintf("[WiiStation] CheckCdrom -> %d\n", ret);

		if (CdromId[0])
			wiiu_load_memory_cards();
		wiiu_bstage(39, "mcd2<");
	}

	SPU_registerCallback(SPUirq);
	SPU_registerScheduleCb(SPUschedule);
	ret = SPU_init();
	if (ret) SysPrintf("[WiiStation] SPU_init error: %d\n", ret);
	ret = SPU_open();
	wiiu_bstage(40, "SPU_open<");
	if (ret) SysPrintf("[WiiStation] SPU_open error: %d\n", ret);
	else ((void)0);
	wiiu_bstage(41, "psxReset>");
	wiiu_psx_boot_reset("first boot");
	wiiu_bstage(42, "psxReset<");
	return 0;
}

void SysClose(void) {
	psxShutdown();
}

extern "C" int stop;
extern "C" unsigned long wiiu_exc_count;
extern "C" u32 wiiu_debug_deliver_event(u32, u32);
extern "C" R3000Acpu *psxCpu;
extern "C" int wiiu_quit_poll(void);
extern "C" volatile int wiiu_backgrounded;
extern "C" volatile int wiiu_exit_menu_req;
extern "C" volatile int wiiu_os_quit;
extern "C" unsigned int wiiu_jit_emits, wiiu_jit_invalidates, wiiu_wx_switches;

extern "C" volatile int wiiu_state_request = 0;
extern "C" volatile int wiiu_shot_request = 0;
extern "C" volatile int wiiu_p2_test = 0;
extern "C" int wiiu_menu_active(void);
extern int wiiu_mcd_trace;
extern "C" void wiiu_mcd_cmd_log(unsigned char cmd) {
	static int n;
	if (!wiiu_mcd_trace) return;
	if (n < 800) { n++; }
}
extern "C" void wiiu_mcd_sel_log(unsigned char sel, int slot, unsigned char flag) {
	static int n;
	if (!wiiu_mcd_trace) return;
	if (n < 800) { n++; }
}
extern "C" void wiiu_mcd_read_log(int slot, int sector, unsigned char d0, unsigned char d1, unsigned char chk) {
	static int n;
	if (!wiiu_mcd_trace) return;
	if (n < 800) { n++; }
}
extern "C" void wiiu_mcd_nodev_log(int slot) {
	extern char McdDisable[2];
	extern char memCard[2];
	static int n;
	if (!wiiu_mcd_trace) return;
	if (n < 64) { n++; }
}
int wiiu_mcd_trace = 0;
int wiiu_bioscall_trace = 0;
extern "C" int wiiu_cardhle = 0;
extern "C" void wiiu_mcd_wr_log(int mcdst, unsigned char val) {
	static int n;
	if (!wiiu_mcd_trace) return;
	if (n < 40) { n++; }
}
extern "C" void wiiu_mcd_tx_log(int mcdst, int parp, unsigned char sent, unsigned char recv) {
	static int n;
	if (!wiiu_mcd_trace) return;
	if (n < 40) { n++; }
}
extern "C" void wiiu_sio_reg_log(int reg, int is_write, unsigned int val) {
	static int n;
	extern unsigned int sio_mcdst(void);
	if (!wiiu_mcd_trace) return;
	if (is_write && n < 96) { n++; }
}
extern "C" void wiiu_mcd_underrun_log(int mcdst, unsigned int parp, unsigned char v) {
	static int n;
	if (!wiiu_mcd_trace) return;
	if (n < 64) { n++; }
}
extern "C" void wiiu_mcd_flagclr_log(int slot, int rdwr, unsigned int parp) {
	if (!wiiu_mcd_trace) return;
}
extern "C" void wiiu_mcd_wdone_log(int rdwr, unsigned int parp, unsigned int bufcount) {
	if (!wiiu_mcd_trace) return;
}
extern "C" unsigned int wiiu_state_loads = 0;
extern "C" unsigned int wiiu_biosvec = 0;
static void wiiu_padld_arm(void);
static void wiiu_pad_state_loaded(void);
extern "C" void wiiu_state_poll(void) {
	if (!wiiu_state_request)
		return;
	int req = wiiu_state_request;
	wiiu_state_request = 0;
	extern int SaveState(void);
	extern int LoadState(void);
	if (req == 3) {
		extern void wiiu_audio_silence(int);
		wiiu_audio_silence(1);
		wiiu_psx_boot_reset("menu reset");
		return;
	}
	int r = (req == 1) ? SaveState() : LoadState();
	SysPrintf("[WiiStation] %s state -> %d\n", req == 1 ? "save" : "load", r);
	if (req == 2 && r == 1) {
		wiiu_state_loads++;
		wiiu_pad_state_loaded();
		wiiu_padld_arm();
	}
}

static void wiiu_save_dir_init(void);
volatile int wiiu_gamecode_seen = 0;
volatile unsigned int wiiu_probe_epoch = 0;
static int wiiu_cap_on = -1;
extern "C" int wiiu_framecap(void) {
	if (wiiu_cap_on < 0) {
		extern int wiiu_cfg_has(const char *);
		wiiu_cap_on = wiiu_cfg_has("nocap") ? 0 : 1;
	}
	return wiiu_cap_on;
}
extern "C" void wiiu_framecap_set(int on) { wiiu_cap_on = on ? 1 : 0; }

static char  s_dcb[2][8192];
static volatile int s_dcur;
static volatile int s_dlen[2];
#define s_dcache (s_dcb[s_dcur])
static int   s_dcache_len = -1;
volatile int wiiu_freeze_site = 0;
static int wiiu_dcache_refresh(void)
{
	if (s_dcache_len == -2) return 0;
	wiiu_freeze_site = FS_SITE_DIRENUM;
	DIR *d = opendir(WS_SD_ROOT);
	wiiu_freeze_site = FS_SITE_NONE;
	if (!d) { s_dcache_len = -2; return 0; }
	int n = 0, nb = !s_dcur;
	char *buf = s_dcb[nb];
	struct dirent *de;
	while ((de = readdir(d)) != NULL && n < (int)sizeof s_dcb[0] - 257) {
		size_t l = strlen(de->d_name) + 1;
		memcpy(buf + n, de->d_name, l);
		n += (int)l;
	}
	closedir(d);
	buf[n] = 0;
	s_dlen[nb] = n;
	s_dcur = nb;
	s_dcache_len = n;
	return 1;
}
static ws_sdscan s_sdscan;
extern "C" void wiiu_sdscan_request(void) { ws_sdscan_request(&s_sdscan); }
extern "C" int wiiu_sd_has(const char *name)
{
	if (!wiiu_opt_allowed(name)) return 0;
	if (s_dcache_len < 0 && wiiu_gx2w_thr() && OSGetCurrentThread() == wiiu_gx2w_thr()) return 0;
	if (s_dcache_len < 0) {
		char p[160];
		snprintf(p, sizeof p, WS_SD_ROOT "/%s", name);
		wiiu_freeze_site = FS_SITE_FLAG_IO;
		FILE *f = fopen(p, "r");
		wiiu_freeze_site = FS_SITE_NONE;
		if (f) { fclose(f); return 1; }
		return 0;
	}
	{ int c = s_dcur;
	  const char *buf = s_dcb[c];
	  int len = s_dlen[c];
	  for (int i = 0; i < len; ) {
		const char *e = buf + i;
		if (!strcmp(e, name)) return 1;
		i += (int)strlen(e) + 1;
	  } }
	return 0;
}

extern "C" int wiiu_sd_consume(const char *name)
{
	if (!wiiu_opt_allowed(name)) return 0;
	char real[64];
	real[0] = 0;
	if (s_dcache_len >= 0) {
		size_t nl = strlen(name);
		for (int i = 0; i < s_dcache_len; ) {
			char *e = s_dcache + i;
			size_t l = strlen(e) + 1;
			if (!strcmp(e, name) ||
			    (l == nl + 5 && !strncmp(e, name, nl) &&
			     !strcmp(e + nl, ".txt"))) {
				snprintf(real, sizeof real, "%s", e);
				e[0] = '\x01';
				break;
			}
			i += (int)l;
		}
		if (!real[0]) return 0;
	} else {
		char p[160];
		snprintf(p, sizeof p,
			 WS_SD_ROOT "/%s", name);
		wiiu_freeze_site = FS_SITE_FLAG_IO;
		FILE *f = fopen(p, "r");
		if (!f) {
			snprintf(p, sizeof p,
				 WS_SD_ROOT "/%s.txt", name);
			f = fopen(p, "r");
			wiiu_freeze_site = FS_SITE_NONE;
			if (!f) return 0;
			snprintf(real, sizeof real, "%s.txt", name);
		} else {
			snprintf(real, sizeof real, "%s", name);
		}
		fclose(f);
	}
	char p[160];
	snprintf(p, sizeof p, WS_SD_ROOT "/%s", real);
	wiiu_freeze_site = FS_SITE_FLAG_RM;
	remove(p);
	wiiu_freeze_site = FS_SITE_NONE;
	return 1;
}

extern "C" void wiiu_emu_tick(void) {
	wiiu_emu_calls++;
	if (wiiu_framecap() && !wiiu_backgrounded) {
		extern unsigned int frame_counter;
		extern double psxGetFps(void);
		static unsigned int cap_f0; static OSTime cap_t0;
		unsigned int fc = frame_counter;
		if (fc != cap_f0) {
			OSTime now = wiiu_tb_now();
			if (!cap_t0) { cap_t0 = now; cap_f0 = fc; }
			else {
				unsigned int prod = fc - cap_f0;
				if (prod >= 240) { cap_t0 = now; cap_f0 = fc; }
				else {
					long long ahead = (long long)
						((double)prod * 1.0e6 / psxGetFps()) -
						(long long)wiiu_tb_us(now - cap_t0);
					if (ahead > 2000)
						OSSleepTicks(OSMicrosecondsToTicks(
							ahead > 30000 ? 30000 : ahead));
				}
			}
		}
	}
	static OSTime hb_last = 0, hb_heavy = 0;
	OSTime hb_now = wiiu_tb_now();
	static OSTime gate500;
	if (!gate500) gate500 = wiiu_ms_ticks(500);
	if (hb_now - hb_last < gate500) return;
	hb_last = hb_now;
	wiiu_emu_alive++;
	wiiu_quit_poll();
	{ extern volatile unsigned int wiiu_fg_reacq_n;
	  static unsigned int tk9_last;
	  if (tk9_last != wiiu_fg_reacq_n) { tk9_last = wiiu_fg_reacq_n;
		  extern void wiiu_log_write_safe(const char *);
		  wiiu_log_write_safe("[tk9] tick post-pump\n"); } }
	{
		extern volatile unsigned long long wiiu_fg_flush_deadline;
		if (wiiu_fg_flush_deadline &&
		    (unsigned long long)OSGetSystemTime() < wiiu_fg_flush_deadline)
			wiiu_log_flush();
	}
	while (wiiu_backgrounded && !wiiu_os_quit) {
		{ extern void wiiu_log_write_safe(const char *);
		  wiiu_log_write_safe("[pk]\n"); }
		wiiu_quit_poll();
		wiiu_emu_alive++;
		static OSTime bg_flush_t;
		OSTime now = OSGetSystemTime();
		if (OSTicksToMilliseconds(now - bg_flush_t) >= 1000) {
			SysPrintf("[procui] parked bg=%d quit=%d\n",
				wiiu_backgrounded, wiiu_os_quit);
			wiiu_log_flush();
			bg_flush_t = now;
		}
		OSSleepTicks(OSMillisecondsToTicks(20));
	}
	if (wiiu_hb_off) return;
	static OSTime gate2000;
	if (!gate2000) gate2000 = wiiu_ms_ticks(2000);
	int heavy = (hb_now - hb_heavy >= gate2000);
	if (heavy) hb_heavy = hb_now;
	if (!wiiu_exiting && heavy && s_boot_pending >= 0) {
		int bi = s_boot_pending;
		s_boot_pending = -1;
		if (bi < s_games_n) {
			wiiu_log_write_safe("[tk0] pick drain\n");
			wiiu_game_boot_rel(s_games_rel[bi]);
			wiiu_log_write_safe("[tk1] boot_rel ret\n");
		}
	}
	{
		if (!wiiu_hb_nofile && !wiiu_exiting && heavy) {
		int sd_first = !s_sdscan.loaded && !s_sdscan.failed;
		unsigned sd_rl0 = s_sdscan.reloads;
		if (ws_sdscan_want_refresh(&s_sdscan)) {
			ws_sdscan_did_refresh(&s_sdscan, wiiu_dcache_refresh());
		}
		wiiu_cfg_load();
		if (sd_first || (s_sdscan.heavy_ticks % 15) == 1 ||
		    (!s_sdscan.old && s_sdscan.reloads != sd_rl0))
			((void)0);
		{
			extern char mcd1Written, mcd2Written;
			extern int SaveMcdByNum(int);
			extern char CdromId[10];
			if (CdromId[0])
				wiiu_load_memory_cards();
			if (wiiu_mcd_loaded && mcd1Written) {
				mcd1Written = 0;
				SysPrintf("[mcdsave] slot1 dirty -> SaveMcdByNum=%d\n", SaveMcdByNum(1));
			}
			if (wiiu_mcd_loaded && mcd2Written) {
				mcd2Written = 0;
				SysPrintf("[mcdsave] slot2 dirty -> SaveMcdByNum=%d\n", SaveMcdByNum(2));
			}
		}
		if (ws_sdscan_apply_due(&s_sdscan)) {
		{
			{
			}
			{
			}
		}
		}
		}
		u32 evh = SWAPu32(*(u32*)(psxM + (0x80086a28 & 0x1fffff)));
		if (wiiu_mcd_trace) {
			int i;
			u32 evcb = SWAPu32(*(u32*)(psxM + 0x120)) & 0x1fffff;
			u32 e1 = evcb + 0x1c, e4 = evcb + 0x70;
			for (i = 0; i < 16; i++) ((void)0);
		}
		{
			extern unsigned long wiiu_sio_w8, wiiu_sio_r8, wiiu_sio_irq;
			extern unsigned long wiiu_sio_merged, wiiu_sio_skipped;
			extern u8 wiiu_sio_lastw[64]; extern int wiiu_sio_lastw_i;
			static int sio_dumped;
			extern unsigned short CtrlReg;
			extern char padType[10];
			extern unsigned long wiiu_pad_calls;
		}
		if (!wiiu_gamecode_seen && psxRegs.pc >= 0x80010000 &&
		    psxRegs.pc < 0x80800000)
			wiiu_gamecode_seen = 1;
		{
			extern u32 event_cycles[];
			static int nib_n;
			{
				static int prev_bg, post_fg_frozen, post_fg_done;
				static unsigned int post_fg_frm;
				int bg = wiiu_backgrounded ? 1 : 0;
				if (prev_bg && !bg) {
					post_fg_frozen = 0;
					post_fg_done = 0;
					post_fg_frm = wiiu_frame_count();
					wiiu_probe_epoch++;
					nib_n = 0;
				}
				prev_bg = bg;
				if (!bg && !post_fg_done && wiiu_gamecode_seen) {
					if (wiiu_frame_count() == post_fg_frm) {
						if (++post_fg_frozen == 4) {
							post_fg_done = 1;
							nib_n = 3;
						}
					} else {
						post_fg_done = 1;
					}
				}
			}
			{
				extern volatile unsigned int wiiu_sdl_pump_stage;
				static unsigned int last_stg, stuck_beats;
				unsigned int stg = wiiu_sdl_pump_stage;
				if (stg && stg == last_stg) {
					if (++stuck_beats == 2) {
						SysPrintf("[pwedge] pump stuck at stage %u\n", stg);
						wiiu_log_flush();
					}
				} else {
					stuck_beats = 0;
				}
				last_stg = stg;
			}
			if ((s32)(next_interupt - psxRegs.cycle) <= 16) {
				if (++nib_n == 4 || (nib_n > 4 && (nib_n % 20) == 0)) {
					extern Rcnt rcnts[];
					for (int i = 0; i < 20; i++)
						if (psxRegs.interrupt & (1u << i))
							((void)0);
					{
						extern u32 psxNextCounter, psxNextsCounter;
					}
					for (int i = 0; i < 5; i++)
						((void)0);
				}
			}
		}
		{
			extern unsigned int wiiu_irq_fire[24];
			extern unsigned int wiiu_cdr_hits, wiiu_cdread_hits;
			extern unsigned int wiiu_spu_irq_n, wiiu_spu_irq_sched_n,
				 wiiu_xa_feed_n;
		}
		{
			static int loopdump;
			if (loopdump < 4 && (psxRegs.pc & 0x1fffff) >= 0x81a00 &&
			    (psxRegs.pc & 0x1fffff) <= 0x81b00) {
				int a;
				u32 a0 = psxRegs.GPR.r[4], v0 = psxRegs.GPR.r[2],
				    v1 = psxRegs.GPR.r[3], sp = psxRegs.GPR.r[29];
				loopdump++;
				if ((a0 & 0x1fffff) < 0x1f0000)
					((void)0);
				if (loopdump == 1)
					for (a = 0x81a00; a < 0x81b00; a += 4)
						((void)0);
			}
		}
		{
			static u32 perf_prev_cyc; static OSTime perf_prev_t;
			static unsigned long long perf_prev_gpu, perf_prev_vout;
			static unsigned long long perf_prev_cpu, perf_prev_io, perf_prev_irq;
			static unsigned long long perf_prev_disp, perf_prev_exc, perf_prev_tick;
			static unsigned int perf_prev_excn, p_gpusrd, p_biosvec;
			static unsigned int p_ur, p_urs, p_ov, p_ovs;
			static unsigned int p_rd, p_rdfl, p_fln;
			static unsigned long long p_flus;
			static int perf_have;
			OSTime perf_now = wiiu_tb_now();
			if (perf_have) {
				u64 dms = wiiu_tb_ms(perf_now - perf_prev_t);
				u32 dcyc = psxRegs.cycle - perf_prev_cyc;
				if (dms) {
					unsigned long long dgpu = OSTicksToMicroseconds(
						wiiu_gpu_us - perf_prev_gpu);
					unsigned long long dvout = wiiu_vout_us - perf_prev_vout;
					unsigned long long dcpu = wiiu_cpu_us - perf_prev_cpu;
					unsigned long long dirq = wiiu_irq_us - perf_prev_irq;
					unsigned long long ddisp = wiiu_disp_us - perf_prev_disp;
					unsigned long long dexc = wiiu_exc_us - perf_prev_exc;
					unsigned long long dtick = wiiu_tick_us - perf_prev_tick;
					unsigned int         dexc_n = wiiu_exc_n - perf_prev_excn;
					unsigned long long dio  = wiiu_tb_us(wiiu_io_us - perf_prev_io);
					unsigned khz = (unsigned)(dcyc / dms);
					unsigned pct = (unsigned)((u64)dcyc * 100 / (dms * 33869u));
					wiiu_rt_set((int)pct);
				}
			}
			perf_prev_cyc = psxRegs.cycle; perf_prev_t = perf_now; perf_have = 1;
		}
		if (!wiiu_hb_nodeliver) {
			static int pending_hits;
			int waiting = evh == 0xf1000000 &&
			              ((psxRegs.pc & 0x1fffff) == 0x6cacc || psxRegs.pc < 0x10000);
			if (waiting) {
				if (++pending_hits >= 3) {
					pending_hits = 0;
					wiiu_debug_deliver_event(0xf0000009, 0x20);
				}
			} else {
				pending_hits = 0;
			}
		}
	}
	return;
}
extern "C" void wiiu_early_flags(void) {
	wiiu_crashmenu   = wiiu_sd_flag("crashmenu");
}
static void hb_start(void) {
	wiiu_early_flags();
}

void go(void) {
	stop = 0;
	SysPrintf("[WiiStation] go(): entering main CPU loop\n");
	OSSetThreadStackUsage(OSGetCurrentThread());
	hb_start();
	psxCpu->Execute();
	wiiu_log_write_safe("[go9] Execute returned\n");
	SysPrintf("[WiiStation] go(): Execute returned\n");
}

void SysStartCPU(void) {
	go();
}

#include "../../gpu.h"
#include "../../Gamecube/fileBrowser/fileBrowser.h"
#include "../../Gamecube/wiiSXconfig.h"
#include "../../plugins.h"

static fileBrowser_file wiiu_save_dir;
fileBrowser_file* saveFile_dir = &wiiu_save_dir;

static int wiiu_saveFile_readFile(fileBrowser_file* f, void* d, unsigned int l) {
	FILE *fp = fopen(f->name, "rb");
	if (!fp) return 0;
	fseek(fp, f->offset, SEEK_SET);
	int r = (int)fread(d, 1, l, fp);
	fclose(fp);
	if (r > 0) f->offset += r;
	return r;
}
static int wiiu_saveFile_writeFile(fileBrowser_file* f, void* d, unsigned int l) {
	FILE *fp = fopen(f->name, "r+b");
	if (!fp) fp = fopen(f->name, "wb");
	if (!fp) return 0;
	fseek(fp, f->offset, SEEK_SET);
	int r = (int)fwrite(d, 1, l, fp);
	fclose(fp);
	if (r > 0) f->offset += r;
	return r;
}
int (*saveFile_readFile)(fileBrowser_file*, void*, unsigned int) = wiiu_saveFile_readFile;
int (*saveFile_writeFile)(fileBrowser_file*, void*, unsigned int) = wiiu_saveFile_writeFile;

static void wiiu_save_dir_init(void) {
	if (wiiu_save_dir.name[0]) return;
	wiiu_fs_init();
	snprintf(wiiu_save_dir.name, sizeof(wiiu_save_dir.name),
		 WS_SD_ROOT "/saves");
	FSMakeDir(&wiiu_fs_client, &wiiu_fs_cmd_cpu, "/vol/external01/" WS_SD_DIR,
		  FS_ERROR_FLAG_ALL);
	FSMakeDir(&wiiu_fs_client, &wiiu_fs_cmd_cpu, "/vol/external01/" WS_SD_DIR "/saves",
		  FS_ERROR_FLAG_ALL);
	FSMakeDir(&wiiu_fs_client, &wiiu_fs_cmd_cpu, "/vol/external01/" WS_SD_DIR "/states",
		  FS_ERROR_FLAG_ALL);
	FSMakeDir(&wiiu_fs_client, &wiiu_fs_cmd_cpu, "/vol/external01/" WS_SD_DIR "/shots",
		  FS_ERROR_FLAG_ALL);
}

static void wiiu_load_memory_cards(void) {
	extern char CdromId[10];
	extern int LoadMcd(int, fileBrowser_file *);
	extern void sio_format_all_cards(void);
	if (wiiu_mcd_loaded) return;
	sio_format_all_cards();
	wiiu_bstage(43, "save_dir_init>");
	wiiu_save_dir_init();
	wiiu_bstage(44, "LoadMcd1>");
	int r1 = LoadMcd(1, saveFile_dir);
	wiiu_bstage(45, "LoadMcd2>");
	int r2 = LoadMcd(2, saveFile_dir);
	wiiu_bstage(46, "LoadMcd<");
	SysPrintf("[WiiStation] LoadMcd id=%s r1=%d r2=%d\n", CdromId, r1, r2);
	wiiu_mcd_loaded = 1;
}

u32 next_interupt = 0;
u32 event_cycles[PSXINT_COUNT] = {0};

extern "C" {
long DF_SPUinit(void);
long DF_SPUopen(void);
long DF_SPUclose(void);
long DF_SPUshutdown(void);
void DF_SPUregisterCallback(void (*cb)(int));
void DF_SPUregisterScheduleCb(void (*cb)(unsigned int));
void DF_SPUwriteRegister(unsigned long, unsigned short, unsigned int);
unsigned short DF_SPUreadRegister(unsigned long, unsigned int);
void DF_SPUwriteDMAMem(unsigned short *, int, unsigned int);
void DF_SPUreadDMAMem(unsigned short *, int, unsigned int);
void DF_SPUasync(unsigned int, unsigned int, unsigned int);
void DF_SPUplayADPCMchannel(xa_decode_t *, unsigned int, int);
int DF_SPUplayCDDAchannel(short *, int, unsigned int, int);
void DF_SPUsetCDvol(unsigned char, unsigned char, unsigned char, unsigned char, unsigned int);
long DF_SPUfreeze(unsigned long, SPUFreeze_t *, unsigned int);
void SPUirq(int);
void SPUschedule(unsigned int);
}

SPUasync SPU_async = DF_SPUasync;
SPUinit SPU_init = DF_SPUinit;
SPUopen SPU_open = DF_SPUopen;
SPUclose SPU_close = DF_SPUclose;
SPUshutdown SPU_shutdown = DF_SPUshutdown;
SPUregisterCallback SPU_registerCallback = DF_SPUregisterCallback;
SPUregisterScheduleCb SPU_registerScheduleCb = DF_SPUregisterScheduleCb;
char interlacedMode = 0;
char lightGun = 1;
int backFromMenu = 0;
char padType[10] = { PADTYPE_WII, PADTYPE_NONE };
char memCard[2] = {MEMCARD_ENABLE, MEMCARD_ENABLE};
gpu_t *gpuPtr = &newSoftGpu;
int stop = 0;
bool needInitCpu = true;
char LoadCdBios = 0;

SPUwriteRegister SPU_writeRegister = DF_SPUwriteRegister;
SPUreadRegister SPU_readRegister = DF_SPUreadRegister;
SPUwriteDMAMem SPU_writeDMAMem = DF_SPUwriteDMAMem;
SPUreadDMAMem SPU_readDMAMem = DF_SPUreadDMAMem;
SPUplayADPCMchannel SPU_playADPCMchannel = DF_SPUplayADPCMchannel;
SPUplayCDDAchannel SPU_playCDDAchannel = DF_SPUplayCDDAchannel;
SPUsetCDvol SPU_setCDvol = DF_SPUsetCDvol;

extern int strnicmp(const char *s1, const char *s2, size_t n);
int strnicmp(const char *s1, const char *s2, size_t n) { return strncasecmp(s1, s2, n); }

void SSS_SetMultiPad(int pad, int mpad) { (void)pad; (void)mpad; }
void ClosePlugins(void) { }
void pauseRemovalThread(void) { }
void continueRemovalThread(void) { }
void LoadingBar_showBar(float p, const char *s) { (void)p; (void)s; }
char forceNTSC = 0;

CDRinit CDR_init = NULL;
CDRshutdown CDR_shutdown = NULL;
CDRopen CDR_open = NULL;
CDRclose CDR_close = NULL;
CDRtest CDR_test = NULL;
CDRgetTN CDR_getTN = NULL;
CDRgetTD CDR_getTD = NULL;
CDRreadTrack CDR_readTrack = NULL;
CDRgetBuffer CDR_getBuffer = NULL;
CDRgetBufferSub CDR_getBufferSub = NULL;
CDRplay CDR_play = NULL;
CDRstop CDR_stop = NULL;
CDRgetStatus CDR_getStatus = NULL;
CDRgetDriveLetter CDR_getDriveLetter = NULL;
CDRconfigure CDR_configure = NULL;
CDRabout CDR_about = NULL;
CDRsetfilename CDR_setfilename = NULL;
CDRreadCDDA CDR_readCDDA = NULL;
CDRgetTE CDR_getTE = NULL;

static s64 wiiu_cd_open_case_time = 0;
void SetCdOpenCaseTime(s64 t) { wiiu_cd_open_case_time = t; }

long CDR__getStatus(struct CdrStat *stat) {
	if (stat) {
		stat->Type = 0;
		stat->Status = (wiiu_cd_open_case_time > (s64)time(NULL)) ? 0x10 : 0;
	}
	return 0;
}
char *CDR__getDriveLetter(void) { return NULL; }
long CDR__configure(void) { return 0; }
long CDR__test(void) { return 0; }
void CDR__about(void) { }
long CDR__setfilename(char *f) { (void)f; return 0; }

bool executingBios = false;
char fastLoad = 0;
#ifdef __WIIU__
BOOL canSwapFrameBuf = FALSE;
#endif

fileBrowser_file isoFile;
fileBrowser_file cddaFile;
fileBrowser_file subFile;

static int wiiu_isoFile_open(fileBrowser_file *f) {
	struct stat st;
	if (stat(f->name, &st) == 0) {
		f->offset = 0;
		f->discoffset = 0;
		f->size = (unsigned int)st.st_size;
		return 0;
	}
	return FILE_BROWSER_ERROR_NO_FILE;
}
int (*isoFile_open)(fileBrowser_file*) = wiiu_isoFile_open;

static int wiiu_isoFile_readFile(fileBrowser_file* f, void* d, unsigned int l) {
	FILE *fp = fopen(f->name, "rb");
	if (!fp) return FILE_BROWSER_ERROR;
	fseek(fp, f->offset, SEEK_SET);
	int r = (int)fread(d, 1, l, fp);
	fclose(fp);
	if (r > 0) f->offset += r;
	return r;
}
static int wiiu_isoFile_seekFile(fileBrowser_file* f, unsigned int o, unsigned int w) {
	if (w == FILE_BROWSER_SEEK_SET) f->offset = o;
	else if (w == FILE_BROWSER_SEEK_CUR) f->offset += o;
	else f->offset = f->size + o;
	return 0;
}
int (*isoFile_readFile)(fileBrowser_file*, void*, unsigned int) = wiiu_isoFile_readFile;
int (*isoFile_seekFile)(fileBrowser_file*, unsigned int, unsigned int) = wiiu_isoFile_seekFile;

void SetIsoFile(const char *filename) {
	if (filename == NULL) { isoFile.name[0] = '\0'; return; }
	strncpy(isoFile.name, filename, FILE_BROWSER_MAX_PATH_LEN - 1);
	isoFile.name[FILE_BROWSER_MAX_PATH_LEN - 1] = '\0';
}

SPUfreeze SPU_freeze = (SPUfreeze)DF_SPUfreeze;

static long wiiu_net_sendData(void *d, int l, int i) { (void)d; (void)l; (void)i; return 0; }
static long wiiu_net_recvData(void *d, int l, int i) { (void)d; (void)l; (void)i; return 0; }
NETsendData NET_sendData = wiiu_net_sendData;
NETrecvData NET_recvData = wiiu_net_recvData;
static unsigned char wiiu_pad_buf[16] = { 0x00, 0x41, 0x5a, 0xff, 0xff,
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static int wiiu_pad_bufc = 1, wiiu_pad_bufcount = 4;
static unsigned wiiu_pad_startpolls;
static int wiiu_padld_left, wiiu_padld_n;
static unsigned char wiiu_padld_b[6];
extern "C" unsigned int sio_padst(void), sio_parp(void), sio_bufcount(void);
extern "C" unsigned short CtrlReg;
static void wiiu_pad_seats_init(void);
static void wiiu_pad_state_loaded(void)
{
	static const unsigned char rel[5] = { 0x00, 0x41, 0x5a, 0xff, 0xff };
	wiiu_pad_seats_init();
	if (wiiu_padseat_released(CtrlReg, padType[1] != PADTYPE_NONE))
		memcpy(wiiu_pad_buf, rel, 5);
	else memset(wiiu_pad_buf, 0xff, 5);
	wiiu_pad_bufcount = 4;
	wiiu_pad_bufc = wiiu_padseat_bufc(sio_padst(), sio_parp());
}
static void wiiu_padld_arm(void)
{
	wiiu_padld_n = 0; wiiu_padld_left = 6;
}
static void wiiu_padld_ret(unsigned char v)
{
	if (wiiu_padld_left <= 0) return;
	wiiu_padld_b[wiiu_padld_n++] = v;
	if (--wiiu_padld_left == 0)
		((void)0);
}
static int wiiu_vpad_inited;

unsigned long wiiu_pad_calls;

static_assert((unsigned)VPAD_BUTTON_R == WPRT_VPAD_R, "WPRT_VPAD_R");
static_assert((unsigned)VPAD_BUTTON_L == WPRT_VPAD_L, "WPRT_VPAD_L");
static_assert((unsigned)VPAD_BUTTON_ZR == WPRT_VPAD_ZR, "WPRT_VPAD_ZR");
static_assert((unsigned)VPAD_BUTTON_ZL == WPRT_VPAD_ZL, "WPRT_VPAD_ZL");
static_assert((unsigned)VPAD_BUTTON_DOWN == WPRT_VPAD_DOWN, "WPRT_VPAD_DOWN");
static_assert((unsigned)VPAD_BUTTON_UP == WPRT_VPAD_UP, "WPRT_VPAD_UP");
static_assert((unsigned)VPAD_BUTTON_RIGHT == WPRT_VPAD_RIGHT, "WPRT_VPAD_RIGHT");
static_assert((unsigned)VPAD_BUTTON_LEFT == WPRT_VPAD_LEFT, "WPRT_VPAD_LEFT");
static_assert((unsigned)VPAD_BUTTON_Y == WPRT_VPAD_Y, "WPRT_VPAD_Y");
static_assert((unsigned)VPAD_BUTTON_X == WPRT_VPAD_X, "WPRT_VPAD_X");
static_assert((unsigned)VPAD_BUTTON_B == WPRT_VPAD_B, "WPRT_VPAD_B");
static_assert((unsigned)VPAD_BUTTON_A == WPRT_VPAD_A, "WPRT_VPAD_A");
static_assert((unsigned)VPAD_BUTTON_MINUS == WPRT_VPAD_MINUS, "WPRT_VPAD_MINUS");
static_assert((unsigned)VPAD_BUTTON_PLUS == WPRT_VPAD_PLUS, "WPRT_VPAD_PLUS");
static_assert((unsigned)VPAD_BUTTON_STICK_R == WPRT_VPAD_STICK_R, "WPRT_VPAD_STICK_R");
static_assert((unsigned)VPAD_BUTTON_STICK_L == WPRT_VPAD_STICK_L, "WPRT_VPAD_STICK_L");
static_assert((unsigned)WPAD_PRO_BUTTON_UP == WPRT_PRO_UP, "WPRT_PRO_UP");
static_assert((unsigned)WPAD_PRO_BUTTON_LEFT == WPRT_PRO_LEFT, "WPRT_PRO_LEFT");
static_assert((unsigned)WPAD_PRO_BUTTON_ZR == WPRT_PRO_ZR, "WPRT_PRO_ZR");
static_assert((unsigned)WPAD_PRO_BUTTON_X == WPRT_PRO_X, "WPRT_PRO_X");
static_assert((unsigned)WPAD_PRO_BUTTON_A == WPRT_PRO_A, "WPRT_PRO_A");
static_assert((unsigned)WPAD_PRO_BUTTON_Y == WPRT_PRO_Y, "WPRT_PRO_Y");
static_assert((unsigned)WPAD_PRO_BUTTON_B == WPRT_PRO_B, "WPRT_PRO_B");
static_assert((unsigned)WPAD_PRO_BUTTON_ZL == WPRT_PRO_ZL, "WPRT_PRO_ZL");
static_assert((unsigned)WPAD_PRO_BUTTON_R == WPRT_PRO_R, "WPRT_PRO_R");
static_assert((unsigned)WPAD_PRO_BUTTON_PLUS == WPRT_PRO_PLUS, "WPRT_PRO_PLUS");
static_assert((unsigned)WPAD_PRO_BUTTON_MINUS == WPRT_PRO_MINUS, "WPRT_PRO_MINUS");
static_assert((unsigned)WPAD_PRO_BUTTON_L == WPRT_PRO_L, "WPRT_PRO_L");
static_assert((unsigned)WPAD_PRO_BUTTON_DOWN == WPRT_PRO_DOWN, "WPRT_PRO_DOWN");
static_assert((unsigned)WPAD_PRO_BUTTON_RIGHT == WPRT_PRO_RIGHT, "WPRT_PRO_RIGHT");
static_assert((unsigned)WPAD_PRO_BUTTON_STICK_R == WPRT_PRO_STICK_R, "WPRT_PRO_STICK_R");
static_assert((unsigned)WPAD_PRO_BUTTON_STICK_L == WPRT_PRO_STICK_L, "WPRT_PRO_STICK_L");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_UP == WPRT_CL_UP, "WPRT_CL_UP");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_LEFT == WPRT_CL_LEFT, "WPRT_CL_LEFT");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_ZR == WPRT_CL_ZR, "WPRT_CL_ZR");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_X == WPRT_CL_X, "WPRT_CL_X");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_A == WPRT_CL_A, "WPRT_CL_A");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_Y == WPRT_CL_Y, "WPRT_CL_Y");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_B == WPRT_CL_B, "WPRT_CL_B");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_ZL == WPRT_CL_ZL, "WPRT_CL_ZL");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_R == WPRT_CL_R, "WPRT_CL_R");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_PLUS == WPRT_CL_PLUS, "WPRT_CL_PLUS");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_MINUS == WPRT_CL_MINUS, "WPRT_CL_MINUS");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_L == WPRT_CL_L, "WPRT_CL_L");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_DOWN == WPRT_CL_DOWN, "WPRT_CL_DOWN");
static_assert((unsigned)WPAD_CLASSIC_BUTTON_RIGHT == WPRT_CL_RIGHT, "WPRT_CL_RIGHT");

#define WP_NDEV WIIU_PAD_MAXDEV
static int s_p1_miss;
static unsigned char s_seat[2]     = { WPS_AUTO, WPS_NONE };
static unsigned char s_seat_req[2] = { WPS_AUTO, WPS_NONE };
static volatile int  s_seat_dirty;
static int           s_seat_init;
static unsigned char s_dpres[WP_NDEV];
static unsigned char s_dmiss[WP_NDEV];
static unsigned char s_dcode[WP_NDEV];
static wiiu_pad_dev  s_pdev[2][WP_NDEV];
static volatile int  s_pdn[2], s_pdcur;
static wprt_pl       s_p2pl;
static unsigned      s_p2_word = 0xffff;
static int           s_p2_conn;
static int           s_p2_swallow;
unsigned long        wiiu_pad2_calls;
static wpm_table     s_ltab[2];
static wpm_table     s_ldef;
static char          s_lstem[2][WPRT_STEM_MAX + 1];
static uint8_t       s_lheld[WP_NDEV][2];
static wpm_table     s_lreq[2];
static char          s_lreq_stem[2][WPRT_STEM_MAX + 1];
static volatile int  s_lay_dirty;

static void wiiu_pad_layout_log(void)
{
}

static void wiiu_pad_seat_log(void)
{
}
static void wiiu_pad_seats_init(void)
{
	if (s_seat_init) return;
	s_seat_init = 1;
	const char *c1 = wiiu_cfg_get("pad_p1"), *c2 = wiiu_cfg_get("pad_p2");
	unsigned char f1 = WPS_AUTO, f2 = WPS_NONE;
	char l1[WPRT_STEM_MAX + 1] = "", l2[WPRT_STEM_MAX + 1] = "";
	wpm_default(&s_ldef);
	s_ltab[0] = s_ltab[1] = s_ldef;
	if (wiiu_sd_has("pad_seats.txt")) {
		char t[160] = "";
		FILE *f = fopen(WS_SD_ROOT "/pad_seats.txt", "r");
		if (f) { size_t n = fread(t, 1, sizeof t - 1, f); t[n] = 0; fclose(f); }
		wprt_parse_seats_file(t, &f1, &f2);
		wprt_parse_seats_layouts(t, l1, l2);
	}
	for (int pl = 0; pl < 2; pl++) {
		const char *st = pl ? l2 : l1;
		if (st[0] && wiiu_padlay_boot(st, &s_ltab[pl]) == 0) strcpy(s_lstem[pl], st);
		else s_ltab[pl] = s_ldef;
	}
	s_seat[0] = s_seat_req[0] = c1 ? wprt_parse_seat(c1, 1) : f1;
	s_seat[1] = s_seat_req[1] = c2 ? wprt_parse_seat(c2, 2) : f2;
	if (s_seat[0] == s_seat[1] && s_seat[1] != WPS_NONE)
		s_seat[0] = s_seat_req[0] = WPS_AUTO;
	padType[1] = s_seat[1] != WPS_NONE ? PADTYPE_WII : PADTYPE_NONE;
	wiiu_pad_seat_log();
	if (s_lstem[0][0] || s_lstem[1][0]) wiiu_pad_layout_log();
}
static void wiiu_pad_seats_save(void)
{
	char t[160];
	extern void wiiu_sdscan_request(void);
	if (wprt_seats_text(t, sizeof t, s_seat[0], s_seat[1], s_lstem[0], s_lstem[1]) < 0) return;
	FILE *f = fopen(WS_SD_ROOT "/pad_seats.txt", "w");
	int ok = f && fputs(t, f) >= 0;
	if (f && fclose(f) != 0) ok = 0;
	if (!ok) ((void)0);
	wiiu_sdscan_request();
}
static void wiiu_pad_seats_apply(void)
{
	s_seat_dirty = 0;
	if (s_seat[0] == s_seat_req[0] && s_seat[1] == s_seat_req[1]) return;
	s_seat[0] = s_seat_req[0];
	s_seat[1] = s_seat_req[1];
	padType[1] = s_seat[1] != WPS_NONE ? PADTYPE_WII : PADTYPE_NONE;
	memset(&s_p2pl, 0, sizeof s_p2pl);
	s_p2_word = 0xffff; s_p2_conn = 0;
	wiiu_pad_seat_log();
	wiiu_pad_seats_save();
	if (wiiu_cfg_get("pad_p1") || wiiu_cfg_get("pad_p2"))
		((void)0);
}
extern "C" void wiiu_pad_layout_request(int pl, const wpm_table *t, const char *stem)
{
	int i = pl == 2;
	s_lreq[i] = *t;
	snprintf(s_lreq_stem[i], sizeof s_lreq_stem[i], "%s", stem ? stem : "");
	s_lay_dirty = 1;
}
extern "C" const char *wiiu_pad_layout_stem(int pl)
{
	return s_lstem[pl == 2];
}
static void wiiu_pad_layouts_apply(void)
{
	int ch = 0;
	s_lay_dirty = 0;
	for (int i = 0; i < 2; i++) {
		if (strcmp(s_lstem[i], s_lreq_stem[i]) || !wpm_equal(&s_ltab[i], &s_lreq[i]) ||
		    s_ltab[i].identity != s_lreq[i].identity) {
			s_ltab[i] = s_lreq[i];
			strcpy(s_lstem[i], s_lreq_stem[i]);
			ch = 1;
		}
	}
	if (!ch) return;
	memset(s_lheld, 0, sizeof s_lheld);
	wiiu_pad_layout_log();
	wiiu_pad_seats_save();
}
extern "C" void wiiu_pad_settings_flush(void)
{
	if (s_seat_dirty) wiiu_pad_seats_apply();
	if (s_lay_dirty) wiiu_pad_layouts_apply();
}
extern "C" int wiiu_pad_devices(wiiu_pad_dev *out, int max)
{
	int c = s_pdcur, n = s_pdn[c];
	if (n > max) n = max;
	if (n > 0) memcpy(out, s_pdev[c], n * sizeof *out);
	return n;
}
extern "C" unsigned char wiiu_pad_seat(int player)
{
	return s_seat[player == 2];
}
extern "C" void wiiu_pad_seat_request(int player, unsigned char code)
{
	wprt_request(s_seat_req, player, code);
	s_seat_dirty = 1;
}
extern "C" const char *wiiu_pad_seat_name(unsigned char code)
{
	return wprt_seat_name(code);
}

static void wiiu_pad_dev_note(int i, int ok, unsigned char code, int scanned)
{
	unsigned char was = s_dpres[i];
	if (ok) { s_dpres[i] = 1; s_dmiss[i] = 0; s_dcode[i] = code; }
	else if (was) {
		if (scanned && ++s_dmiss[i] >= 60) s_dpres[i] = 0;
		else s_dpres[i] = 2;
	}
	if (!was != !s_dpres[i])
		((void)0);
}
static inline int wiiu_pad_idx(unsigned char code)
{
	return WPS_KIND(code) == WPK_GAMEPAD ? 0 : 1 + WPS_CHAN(code);
}

static int s_menu_src;
extern "C" int wiiu_pad_menu_src(void) { return s_menu_src; }

static unsigned wiiu_pad_menu(unsigned p1, unsigned extra, unsigned game)
{
	extern u16 wiiu_menu_pad(u16 btn);
	static int s_gsw;
	unsigned in = p1 & extra;
	unsigned r = wiiu_menu_pad((u16)in);
	if (wiiu_menu_active() || r != in) { s_gsw = 1; return r; }
	if (s_gsw) {
		if ((game & 0xffff) != 0xffff) return 0xffff;
		s_gsw = 0;
	}
	return game;
}

struct wiiu_padg {
	u16 ap, ap2;
	unsigned h;
	unsigned w1, extra;
	int any1;
	unsigned ctl1;
	int nd1;
	unsigned char dx[WP_NDEV];
	float stk[WP_NDEV][2][2];
	unsigned wu1, wu2;
	unsigned wuw;
};

static unsigned wiiu_pad_game1(const wiiu_padg *g, unsigned consumed, unsigned ap)
{
	static const float z[2][2] = { { 0, 0 }, { 0, 0 } };
	uint8_t dh[2] = { 0, 0 };
	unsigned w = wpm_game_word(&s_ltab[0], g->ctl1, g->wu1, z, dh, consumed, ap);
	for (int i = 0; i < g->nd1; i++)
		w &= wpm_apply(&s_ltab[0], 0, g->stk[i], s_lheld[g->dx[i]]);
	return w;
}

static int wiiu_pad_p1(unsigned int *btn, const wiiu_padg *g)
{
	static unsigned int last_btn = 0xffff;
	static unsigned int last_game = 0xffff;
	static int ever_read;
	u16 ap = g->ap;
	unsigned h = g->h;
	const int lay = !s_ltab[0].identity;
	unsigned game = 0xffff;

	if (!g->any1) {
		if (ever_read && s_p1_miss < 60) {
			s_p1_miss++;
			*btn = last_btn & ~ap;
			if (lay) game = last_game & ~(unsigned)ap;
			*btn = wiiu_pad_menu(*btn, g->extra, lay ? game : *btn);
			return 1;
		}
		(void)wiiu_pad_menu(0xffff, g->extra, 0xffff);
		return 0;
	}
	s_p1_miss = 0;
	ever_read = 1;

	*btn = g->w1;
	last_btn = *btn;
	*btn &= ~ap;
	const unsigned before = *btn;

	{
		static int repair_latch;
		int repair = (h & VPAD_BUTTON_TV) != 0;
		if (!repair && (*btn & 0x0007) == 0) {
			repair = 1;
			*btn |= 0x0007;
		}
		if (repair && !repair_latch) {
			extern void wiiu_display_repair(void);
			wiiu_display_repair();
		}
		repair_latch = repair;
	}

	{
		int combo = ((*btn & 0x0006) == 0);
		static int combo_latch;
		if (combo)
			*btn |= 0x0006;
		if (combo && !combo_latch)
			wiiu_cd_swap_next();
		combo_latch = combo;
	}

	if (lay) {
		unsigned consumed = *btn & ~before;
		last_game = wiiu_pad_game1(g, consumed, 0);
		game = last_game & ~(ap & ~consumed);
	}

	*btn = wiiu_pad_menu(*btn, g->extra, lay ? game : *btn);
	return 1;
}

static int wiiu_pad_read(unsigned int *btn)
{
	static int last_logged_err = -999;
	static u32 last_logged_hold;
	static unsigned int calls;
	static u32 kpad_logged = 0xffffffff;
	static int kpad_inited;
	VPADStatus st;
	VPADReadError err = VPAD_READ_UNINITIALIZED;
	wiiu_padg g;
	int ret, ch, i;

	wiiu_pad_seats_init();
	{ static int s_hwp = -1;
	  if (s_hwp < 0) { s_hwp = OSGetCodegenCore() != 0; wprt_vpad_hw = s_hwp;
	                   } }
	if (s_seat_dirty && !wiiu_menu_active()) wiiu_pad_seats_apply();
	if (s_lay_dirty && !wiiu_menu_active()) wiiu_pad_layouts_apply();
	g.ap = 0; g.ap2 = 0; g.wu1 = 0; g.wu2 = 0;

	if (!wiiu_vpad_inited) { VPADInit(); wiiu_vpad_inited = 1; }
	ret = VPADRead(VPAD_CHAN_0, &st, 1, &err);
	if (ret <= 0) memset(&st, 0, sizeof st);
	++calls; wiiu_pad_calls = calls;
	if ((int)err != last_logged_err ||
	    (ret > 0 && st.hold != last_logged_hold) ||
	    !(calls & 0x3ffff)) {
		last_logged_err = (int)err;
		if (ret > 0) last_logged_hold = st.hold;
	}
	wiiu_pad_dev_note(0, ret > 0 && err == VPAD_READ_SUCCESS,
	                  WPS_CODE(WPK_GAMEPAD, 0), 1);
	g.h = (ret > 0) ? wprt_vpad_h(st.hold) : 0;
	if (ret > 0 && wiiu_menu_active()) {
		extern void wiiu_menu_touch(int touched, int x, int y);
		VPADTouchData tc;
		if (st.tpNormal.touched && st.tpNormal.validity == VPAD_VALID) {
			VPADGetTPCalibratedPointEx(VPAD_CHAN_0, VPAD_TP_854X480, &tc, &st.tpNormal);
			wiiu_menu_touch(1, tc.x, tc.y);
		} else wiiu_menu_touch(0, 0, 0);
	}

	u32 kh[4] = { 0, 0, 0, 0 };
	float klx[4] = { 0, 0, 0, 0 }, kly[4] = { 0, 0, 0, 0 };
	float krx[4] = { 0, 0, 0, 0 }, kry[4] = { 0, 0, 0, 0 };
	{
		int wide = s_seat[0] != WPS_AUTO || s_seat[1] != WPS_NONE ||
		           wiiu_menu_active() || !(calls & 31);
		int pro_found = 0;
		if (!kpad_inited) {
			KPADInit();
			WPADEnableURCC(1);
			WPADSetAutoSleepTime(30);
			kpad_inited = 1;
		}
		for (ch = 0; ch < 4; ch++) {
			KPADStatus kst;
			int ok = 0;
			unsigned char code = WPS_CODE(WPK_PRO, ch);
			if (!wide && pro_found) { wiiu_pad_dev_note(1 + ch, 0, code, 0); continue; }
			if (KPADRead((WPADChan)ch, &kst, 1) > 0 &&
			    kst.error == KPAD_ERROR_OK) {
				if (kst.extensionType == WPAD_EXT_PRO_CONTROLLER) {
					kh[ch] = kst.pro.hold;
					klx[ch] = kst.pro.leftStick.x;
					kly[ch] = kst.pro.leftStick.y;
					krx[ch] = kst.pro.rightStick.x;
					kry[ch] = kst.pro.rightStick.y;
					ok = 1;
					if (!pro_found && kh[ch] != kpad_logged) {
						kpad_logged = kh[ch];
					}
					pro_found = 1;
				} else if (kst.extensionType == WPAD_EXT_CLASSIC) {
					kh[ch] = kst.classic.hold;
					klx[ch] = kst.classic.leftStick.x;
					kly[ch] = kst.classic.leftStick.y;
					krx[ch] = kst.classic.rightStick.x;
					kry[ch] = kst.classic.rightStick.y;
					code = WPS_CODE(WPK_CLASSIC, ch);
					ok = 1;
				}
			}
			wiiu_pad_dev_note(1 + ch, ok, ok ? code : s_dcode[1 + ch], 1);
		}
	}

	wprt_dev dl[WP_NDEV];
	int dn = 0;
	for (i = 0; i < WP_NDEV; i++)
		if (s_dpres[i]) { dl[dn].code = s_dcode[i]; dl[dn].ok = s_dpres[i] == 1; dn++; }
	wprt_route r;
	wprt_route_seats(dl, dn, s_seat[0], s_seat[1], &r);
#define WORD_OF(idx, c) ((idx) == 0 ? wprt_dec_vpad(st.hold, st.leftStick.x, st.leftStick.y) \
	: WPS_KIND(c) == WPK_CLASSIC ? wprt_dec_classic(kh[(idx) - 1], klx[(idx) - 1], kly[(idx) - 1]) \
	: wprt_dec_pro(kh[(idx) - 1], klx[(idx) - 1], kly[(idx) - 1]))
#define CTL_OF(idx, c) ((idx) == 0 ? wpm_ctl_vpad(st.hold) \
	: WPS_KIND(c) == WPK_CLASSIC ? wpm_ctl_classic(kh[(idx) - 1]) : wpm_ctl_pro(kh[(idx) - 1]))
#define STK_OF(idx, o) do { \
	if ((idx) == 0) { o[0][0] = st.leftStick.x; o[0][1] = st.leftStick.y; \
	                  o[1][0] = st.rightStick.x; o[1][1] = st.rightStick.y; } \
	else { o[0][0] = klx[(idx) - 1]; o[0][1] = kly[(idx) - 1]; \
	       o[1][0] = krx[(idx) - 1]; o[1][1] = kry[(idx) - 1]; } } while (0)
	const int lay1 = !s_ltab[0].identity, lay2 = !s_ltab[1].identity;
	g.w1 = 0xffff; g.any1 = 0; g.extra = 0xffff;
	s_menu_src = 0;
	g.ctl1 = 0; g.nd1 = 0; g.wuw = 0xffff;
	for (i = 0; i < r.n1; i++) {
		int x = wiiu_pad_idx(r.d1[i]);
		if (s_dpres[x] == 1 || x == 0) {
			unsigned w = WORD_OF(x, r.d1[i]);
			g.w1 &= w;
			if ((w & 0x0009u) == 0) s_menu_src = x == 0 ? 1 : 2;
			if (lay1) {
				g.ctl1 |= CTL_OF(x, r.d1[i]);
				g.dx[g.nd1] = (unsigned char)x;
				STK_OF(x, g.stk[g.nd1]);
				g.nd1++;
			}
		}
		g.any1 |= s_dpres[x] == 1;
	}
	if (g.wu1) {
		static const float z[2][2] = { { 0, 0 }, { 0, 0 } };
		uint8_t dh[2] = { 0, 0 };
		g.wuw = wpm_apply(&s_ldef, g.wu1, z, dh);
		g.w1 &= g.wuw;
	}
	if (!r.p2_plug) {
		s_p2_conn = 0; s_p2_word = 0xffff;
	} else {
		int x = r.d2 ? wiiu_pad_idx(r.d2) : 0, state = r.d2 ? s_dpres[x] : 0;
		unsigned fresh = state == 1 ? WORD_OF(x, r.d2) : 0xffffu, raw;
		if (state == 1) g.extra = fresh;
		if (state == 1 && (fresh & 0x0009u) == 0) s_menu_src = x == 0 ? 1 : 2;
		if (g.wu2) {
			static const float z[2][2] = { { 0, 0 }, { 0, 0 } };
			uint8_t dh[2] = { 0, 0 };
			g.extra &= wpm_apply(&s_ldef, g.wu2, z, dh);
		}
		if (state == 1 && lay2) {
			float sk[2][2];
			STK_OF(x, sk);
			fresh = wpm_apply(&s_ltab[1], CTL_OF(x, r.d2), sk, s_lheld[x]);
		}
		s_p2_conn = wprt_p2_step(&s_p2pl, state, fresh, wiiu_p2_test, &raw);
		s_p2_word = raw;
	}
#undef WORD_OF
#undef CTL_OF
#undef STK_OF
	{
		wiiu_pad_dev *nb = s_pdev[!s_pdcur];
		int n = 0;
		for (i = 0; i < WP_NDEV; i++) {
			if (!s_dpres[i]) continue;
			nb[n].code = s_dcode[i];
			nb[n].player = (unsigned char)(r.d2 == s_dcode[i] && r.d2 ? 2 : 0);
			for (int k = 0; k < r.n1; k++)
				if (r.d1[k] == s_dcode[i]) nb[n].player = 1;
			n++;
		}
		if (n != s_pdn[s_pdcur] || memcmp(nb, s_pdev[s_pdcur], n * sizeof *nb)) {
			s_pdn[!s_pdcur] = n;
			s_pdcur = !s_pdcur;
		}
	}

	int rv = wiiu_pad_p1(btn, &g);

	if (s_p2_conn) {
		if (wiiu_menu_active()) { s_p2_swallow = 1; s_p2_word = 0xffff; }
		else if (s_p2_swallow) {
			if (s_p2_word == 0xffff) s_p2_swallow = 0;
			else s_p2_word = 0xffff;
		}
		if (!s_p2_swallow) {
			s_p2_word &= ~g.ap2;
			if (g.wu2) {
				static const float z[2][2] = { { 0, 0 }, { 0, 0 } };
				uint8_t dh[2] = { 0, 0 };
				s_p2_word &= wpm_apply(&s_ltab[1], g.wu2, z, dh);
			}
		}
	}
	return rv;
}

extern "C" int wiiu_menu_pause_poll(void)
{
	unsigned int b = 0xffff;
	(void)wiiu_pad_read(&b);
	return wiiu_state_request || s_boot_pending >= 0 || wiiu_exit_menu_req;
}

static unsigned char wiiu_pad_startPoll(int pad)
{
	unsigned int btn = 0xffff;
	int connected;
	static u16 last_dbg[3] = { 0xffff, 0xffff, 0xffff };

	if (pad == 2) {
		connected = s_p2_conn;
		btn = s_p2_word;
		wiiu_pad2_calls++;
	} else
		connected = (pad == 1) && wiiu_pad_read(&btn);

	wiiu_pad_startpolls++;
	wiiu_pad_bufc = 0;
	if (connected) {
		wiiu_pad_buf[0] = 0x00;
		wiiu_pad_buf[1] = 0x41;
		wiiu_pad_buf[2] = 0x5a;
		wiiu_pad_buf[3] = btn & 0xff;
		wiiu_pad_buf[4] = btn >> 8;
		{ int pi = pad == 2 ? 2 : 1;
		  if ((u16)btn != last_dbg[pi]) {
			last_dbg[pi] = (u16)btn;
		  } }
	} else {
		memset(wiiu_pad_buf, 0xff, 5);
	}
	wiiu_pad_bufcount = 4;
	{ unsigned char v = wiiu_pad_buf[wiiu_pad_bufc++];
	  wiiu_padld_ret(v);
	  return v; }
}

static unsigned char wiiu_pad_poll(unsigned char a)
{
	(void)a;
	if (wiiu_pad_bufc > wiiu_pad_bufcount) {
		wiiu_padld_ret(0xff);
		return 0xff;
	}
	{ unsigned char v = wiiu_pad_buf[wiiu_pad_bufc++];
	  wiiu_padld_ret(v);
	  return v; }
}
PADstartPoll PAD1_startPoll = wiiu_pad_startPoll;
PADpoll PAD1_poll = wiiu_pad_poll;
PADstartPoll PAD2_startPoll = wiiu_pad_startPoll;
PADpoll PAD2_poll = wiiu_pad_poll;
static long wiiu_sendPadData(void *d, int p) { (void)d; (void)p; return 0; }
static long wiiu_recvPadData(void *d, int p) { (void)d; (void)p; return 0; }
NETsendPadData NET_sendPadData = wiiu_sendPadData;
NETrecvPadData NET_recvPadData = wiiu_recvPadData;

int framesdone = 0;
void SysUpdate(void) { framesdone++; }

}

extern "C" FILE *__real_fopen(const char *path, const char *mode);
extern "C" FILE *__wrap_fopen(const char *path, const char *mode)
{
	if (mode && mode[0] == 'r' && !strchr(mode, '+') && !wiiu_opt_path_read_ok(path)) {
		errno = ENOENT;
		return NULL;
	}
	return __real_fopen(path, mode);
}

extern "C" int wiiu_launch_unattended(void) { return 0; }
