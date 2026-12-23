/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <coreinit/thread.h>
#include <coreinit/mutex.h>
#include <coreinit/condition.h>
#include <coreinit/time.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern void SysPrintf(const char *fmt, ...);
extern int wiiu_cfg_has(const char *);

#define RA_SECT   2352
#define RA_CHUNK  32
#define RA_BYTES  (RA_CHUNK * RA_SECT)
#define RA_N      8

enum { C_FREE, C_WANT, C_READING, C_READY, C_FAIL };

typedef struct {
	volatile int state;
	long off;
	int nbytes;
	unsigned gen;
	unsigned use;
	uint8_t data[RA_BYTES];
} ra_chunk;

static ra_chunk ra[RA_N];
static OSMutex ra_mx;
static OSCondition ra_cv_work, ra_cv_done;
static OSThread ra_thread;
static uint8_t ra_stack[16 * 1024] __attribute__((aligned(16)));
static char ra_path[512];
static volatile unsigned ra_gen;
static FILE *ra_main;
static int ra_on = -1;
static unsigned ra_clock;
static unsigned long long ra_hits, ra_miss, ra_wait_us;

static ra_chunk *find(long off)
{
	for (int i = 0; i < RA_N; i++)
		if (ra[i].state != C_FREE && ra[i].gen == ra_gen && ra[i].off == off)
			return &ra[i];
	return NULL;
}

static ra_chunk *victim(void)
{
	ra_chunk *best = NULL;
	for (int i = 0; i < RA_N; i++) {
		ra_chunk *c = &ra[i];
		if (c->state == C_FREE || c->gen != ra_gen) {
			if (c->state != C_READING) return c;
			continue;
		}
		if (c->state == C_READING || c->state == C_WANT) continue;
		if (!best || c->use < best->use) best = c;
	}
	return best;
}

static ra_chunk *want(long off)
{
	ra_chunk *c = find(off);
	if (c) return c;
	c = victim();
	if (!c) return NULL;
	c->state = C_WANT;
	c->off = off;
	c->gen = ra_gen;
	c->nbytes = 0;
	c->use = ++ra_clock;
	OSSignalCond(&ra_cv_work);
	return c;
}

static int ra_main_fn(int argc, const char **argv)
{
	(void)argc; (void)argv;
	FILE *f = NULL;
	unsigned fgen = ~0u;
	OSLockMutex(&ra_mx);
	for (;;) {
		ra_chunk *c = NULL;
		for (int i = 0; i < RA_N; i++)
			if (ra[i].state == C_WANT && ra[i].gen == ra_gen &&
			    (!c || ra[i].use < c->use))
				c = &ra[i];
		if (!c) { OSWaitCond(&ra_cv_work, &ra_mx); continue; }
		c->state = C_READING;
		long off = c->off;
		unsigned gen = c->gen;
		char path[512];
		strcpy(path, ra_path);
		OSUnlockMutex(&ra_mx);

		if (fgen != gen) {
			if (f) fclose(f);
			f = path[0] ? fopen(path, "rb") : NULL;
			if (f) setvbuf(f, NULL, _IONBF, 0);
			fgen = gen;
		}
		int n = -1;
		if (f && fseek(f, off, SEEK_SET) == 0)
			n = (int)fread(c->data, 1, RA_BYTES, f);

		OSLockMutex(&ra_mx);
		if (c->gen == gen && c->off == off) {
			c->nbytes = n > 0 ? n : 0;
			c->state = n > 0 ? C_READY : C_FAIL;
		}
		OSSignalCond(&ra_cv_done);
	}
	return 0;
}

static void ra_start(void)
{
	ra_on = 0;
	OSInitMutex(&ra_mx);
	OSInitCond(&ra_cv_work);
	OSInitCond(&ra_cv_done);
	if (!OSCreateThread(&ra_thread, ra_main_fn, 0, NULL,
			    ra_stack + sizeof ra_stack, sizeof ra_stack, 15,
			    OS_THREAD_ATTRIB_AFFINITY_CPU2)) {
		SysPrintf("[cdra] thread create failed: direct reads\n");
		return;
	}
	OSSetThreadName(&ra_thread, "cdra");
	OSResumeThread(&ra_thread);
	ra_on = 1;
	SysPrintf("[cdra] read-ahead on: %d x %d sectors, core 2\n",
		  RA_N, RA_CHUNK);
}

void wiiu_cdra_open(const char *path, FILE *f)
{
	if (ra_on < 0) ra_start();
	if (ra_on <= 0) return;
	OSLockMutex(&ra_mx);
	ra_gen++;
	ra_main = f;
	snprintf(ra_path, sizeof ra_path, "%s", path ? path : "");
	OSUnlockMutex(&ra_mx);
	SysPrintf("[cdra] image: %s\n", ra_path);
}

void wiiu_cdra_close(FILE *f)
{
	if (ra_on <= 0 || f != ra_main) return;
	OSLockMutex(&ra_mx);
	ra_gen++;
	ra_main = NULL;
	ra_path[0] = 0;
	OSUnlockMutex(&ra_mx);
}

int wiiu_cdra_read(FILE *f, long off, void *dest, int len)
{
	if (ra_on <= 0 || !f || f != ra_main || !ra_path[0] ||
	    len <= 0 || len > RA_SECT)
		return -1;
	long co = off - off % RA_BYTES;
	if (off + len > co + RA_BYTES)
		return -1;
	int got = -1;
	OSLockMutex(&ra_mx);
	ra_chunk *c = want(co);
	if (!c) { OSUnlockMutex(&ra_mx); return -1; }
	if (c->state == C_READY) ra_hits++;
	else {
		ra_miss++;
		OSTime t0 = OSGetSystemTime();
		while (c->state == C_WANT || c->state == C_READING) {
			OSWaitCond(&ra_cv_done, &ra_mx);
			if (c->gen != ra_gen || c->off != co) { c = NULL; break; }
		}
		ra_wait_us += OSTicksToMicroseconds(OSGetSystemTime() - t0);
	}
	if (c && c->state == C_READY && off - co < c->nbytes) {
		int avail = c->nbytes - (int)(off - co);
		got = len < avail ? len : avail;
		memcpy(dest, c->data + (off - co), got);
		c->use = ++ra_clock;
		want(co + RA_BYTES);
		want(co + 2 * RA_BYTES);
	}
	OSUnlockMutex(&ra_mx);
	if ((ra_hits + ra_miss) % 4096 == 0)
		((void)0);
	return got > 0 ? got : -1;
}
