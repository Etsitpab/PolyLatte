/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <ctype.h>
#include "wiiu_paths.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "wui_pad.h"
#include "wui_targets.h"
#include "wiiu_padlay_api.h"
#include "wiiu_padlay.h"
#include "wiiu_padmap_host.h"
#include "wiiu_padroute.h"

extern void SysPrintf(const char *fmt, ...);
extern void wiiu_sdscan_request(void);

#ifdef WPL_HOST_FS
char wpl_host_root[200];
static const char *wpl_map(const char *p, char *b, size_t n)
{
	static const char pre[] = WS_SD_ROOT "/pads";
	size_t k = sizeof pre - 1;
	if (strncmp(p, pre, k)) { snprintf(b, n, "%s/BADPATH", wpl_host_root); return b; }
	snprintf(b, n, "%s%s", wpl_host_root, p + k);
	return b;
}
static FILE *wpl_host_fopen(const char *p, const char *m) { char b[300]; return fopen(wpl_map(p, b, sizeof b), m); }
static DIR *wpl_host_opendir(const char *p) { char b[300]; return opendir(wpl_map(p, b, sizeof b)); }
static int wpl_host_mkdir(const char *p, int mode) { char b[300]; return mkdir(wpl_map(p, b, sizeof b), (mode_t)mode); }
#define fopen wpl_host_fopen
#define opendir wpl_host_opendir
#define mkdir wpl_host_mkdir
#endif

#define WPL_DIRLIT WS_SD_ROOT "/pads"
#define WPL_FILE_MAX 4096
#define WPL_SCAN_MAX 64

static char *wpl_path(char *b, size_t n, const char *stem)
{
	snprintf(b, n, WPL_DIRLIT "/%s.pad", stem);
	return b;
}

static int wpl_fs_read(const char *stem, char *buf)
{
	char path[96];
	FILE *rf;
	size_t n;
	rf = fopen(
	    wpl_path(path, sizeof path, stem), "rb");
	if (!rf) return -1;
	n = fread(buf, 1, WPL_FILE_MAX + 1, rf);
	fclose(rf);
	if (n > WPL_FILE_MAX) return -1;
	buf[n] = 0;
	return (int)n;
}

static int wpl_fs_write(const char *stem, const char *text, int len)
{
	char path[96];
	FILE *wf;
	int ok;
	mkdir(WPL_DIRLIT, 0777);
	wf = fopen(
	    wpl_path(path, sizeof path, stem), "wb");
	if (!wf) return -1;
	ok = fwrite(text, 1, (size_t)len, wf) == (size_t)len;
	if (fclose(wf)) ok = 0;
	return ok ? 0 : -1;
}

static int wpl_fs_list(char stems[][WPRT_STEM_MAX + 1], int max)
{
	DIR *d = opendir(WPL_DIRLIT);
	struct dirent *e;
	int n = 0, seen = 0;
	if (!d) return 0;
	while (n < max && seen < WPL_SCAN_MAX && (e = readdir(d)) != NULL) {
		size_t l = strlen(e->d_name);
		char stem[WPRT_STEM_MAX + 8];
		seen++;
		if (l < 5 || strcmp(e->d_name + l - 4, ".pad")) continue;
		if (l - 4 > WPRT_STEM_MAX) continue;
		memcpy(stem, e->d_name, l - 4);
		stem[l - 4] = 0;
		if (!wprt_stem_ok(stem)) continue;
		strcpy(stems[n++], stem);
	}
	closedir(d);
	return n;
}

typedef struct { char stem[WPRT_STEM_MAX + 1]; char name[WUI_PAD_NAME]; } wpl_entry;
typedef struct {
	int sel;
	WuiPadPreset pre;
	WuiPadPlayer orig;
} wpl_pl;

static wpl_entry s_ent[WPL_MAX_LAYOUTS];
static int s_n = WPL_PRESETS;
#define WPL_FILES (WPL_MAX_LAYOUTS - WPL_PRESETS)
static const char *const s_pre_stem[WPL_PRESETS] = { "", "swap-xo" };
static const char *const s_pre_name[WPL_PRESETS] = { "PlayStation", "Wii U" };
static WuiPadPreset s_def;
static int s_def_ok;
static wpl_pl s_pl[2];
static int s_started;

static const char *const s_psx_label[17] = {
	"None", "Select", "L3", "R3", "Start", "Up", "Right", "Down", "Left",
	"L2", "R2", "L1", "R1", "Triangle", "Circle", "Cross", "Square"
};
static const char *const s_ctl_label[WPM_NCTL] = {
	"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "L3", "R3",
	"D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "Plus", "Minus"
};

const char *wiiu_psx_label(int target)
{
	return target >= 0 && target <= 16 ? s_psx_label[target] : "?";
}
const char *wiiu_ctl_label(int ctl)
{
	return ctl >= 0 && ctl < WPM_NCTL ? s_ctl_label[ctl] : "?";
}

static void wpl_default_init(void)
{
	char err[96];
	if (s_def_ok) return;
	memset(&s_def, 0, sizeof s_def);
	s_def_ok = wui_pad_parse(&s_def, wpm_default_text, strlen(wpm_default_text), err, sizeof err) ? 1 : 0;
	if (!s_def_ok) SysPrintf("[padlay] built-in Default does not parse: %s\n", err);
}

static void wpl_ent_init(void)
{
	int k;
	for (k = 0; k < WPL_PRESETS; k++) {
		snprintf(s_ent[k].name, sizeof s_ent[k].name, "%s", s_pre_name[k]);
		snprintf(s_ent[k].stem, sizeof s_ent[k].stem, "%s", s_pre_stem[k]);
	}
}

static void wpl_swap_xo(WuiPadPlayer *P)
{
	int c, s, k;
	for (c = 0; c < WPM_NCTL; c++) {
		uint16_t *t = &P->ctl[c].target;
		if (*t == 14) *t = 15; else if (*t == 15) *t = 14;
	}
	for (s = 0; s < 2; s++)
		for (k = 0; k < 4; k++) {
			uint16_t *t = &P->stick[s].four[k].target;
			if (*t == 14) *t = 15; else if (*t == 15) *t = 14;
		}
}

static int wpl_preset(int i, WuiPadPreset *out)
{
	WuiPadPlayer *P;
	if (i < 0 || i >= WPL_PRESETS) return -1;
	wpl_default_init();
	if (!s_def_ok) return -1;
	*out = s_def;
	P = &out->player[0];
	if (i == 1) wpl_swap_xo(P);
	snprintf(out->name, sizeof out->name, "%s", s_pre_name[i]);
	out->readOnly = 1;
	return 0;
}

static int wpl_preset_by_stem(const char *stem)
{
	int k;
	for (k = 0; k < WPL_PRESETS; k++)
		if (!strcmp(stem, s_pre_stem[k])) return k;
	return -1;
}

static int wpl_pi(int pl) { return pl == 2 ? 1 : 0; }

static int wpl_load(const char *stem, WuiPadPreset *out)
{
	static char buf[WPL_FILE_MAX + 2];
	char err[96];
	int n = wpl_fs_read(stem, buf);
	if (n < 0) return -1;
	memset(out, 0, sizeof *out);
	if (!wui_pad_parse(out, buf, (size_t)n, err, sizeof err)) return -1;
	if (!out->name[0]) snprintf(out->name, sizeof out->name, "%s", stem);
	return 0;
}

static int wpl_cmp(const void *a, const void *b)
{
	return strcmp(((const wpl_entry *)a)->stem, ((const wpl_entry *)b)->stem);
}

static void wpl_pick(int pl, int i)
{
	wpl_pl *P = &s_pl[wpl_pi(pl)];
	wpl_default_init();
	wpl_ent_init();
	if (i >= 0 && i < WPL_PRESETS && wpl_preset(i, &P->pre) == 0) {
		P->sel = i;
	} else if (i >= WPL_PRESETS && i < s_n && wpl_load(s_ent[i].stem, &P->pre) == 0) {
		P->sel = i;
	} else {
		if (i >= WPL_PRESETS) SysPrintf("[padlay] p%d: layout '%s' unreadable, PlayStation\n", pl, i < s_n ? s_ent[i].stem : "?");
		P->pre = s_def;
		P->sel = 0;
	}
	P->orig = P->pre.player[0];
}

int wiiu_padlay_open(void)
{
	static char stems[WPL_SCAN_MAX][WPRT_STEM_MAX + 1];
	static wpl_entry tmp[WPL_SCAN_MAX];
	char keep[2][WPRT_STEM_MAX + 1];
	int n, k, m = 0, pl;
	wpl_default_init();
	wpl_ent_init();
	for (pl = 1; pl <= 2; pl++) {
		const wpl_pl *P = &s_pl[pl - 1];
		const char *st;
		if (!s_started) st = wiiu_pad_layout_stem(pl);
		else st = P->sel > 0 && P->sel < s_n ? s_ent[P->sel].stem : "";
		snprintf(keep[pl - 1], sizeof keep[0], "%s", st ? st : "");
	}
	n = wpl_fs_list(stems, WPL_SCAN_MAX);
	for (k = 0; k < n; k++) {
		WuiPadPreset p;
		if (wpl_preset_by_stem(stems[k]) >= 0) continue;
		if (wpl_load(stems[k], &p) != 0) continue;
		memcpy(tmp[m].stem, stems[k], sizeof tmp[m].stem);
		snprintf(tmp[m].name, sizeof tmp[m].name, "%s", p.name);
		m++;
	}
	qsort(tmp, (size_t)m, sizeof tmp[0], wpl_cmp);
	{ const int cap = WPL_FILES;
	  for (int q = 0; q < 2 && m > cap; q++) {
		int j, slot = cap - 1;
		if (!keep[q][0]) continue;
		for (j = cap; j < m && strcmp(tmp[j].stem, keep[q]); j++) ;
		if (j >= m) continue;
		while (slot > 0 && (!strcmp(tmp[slot].stem, keep[0]) || !strcmp(tmp[slot].stem, keep[1]))) slot--;
		{ char sw[sizeof tmp[0]];
		  memcpy(sw, &tmp[slot], sizeof sw); memcpy(&tmp[slot], &tmp[j], sizeof sw); memcpy(&tmp[j], sw, sizeof sw); }
	  } }
	if (m > WPL_FILES) m = WPL_FILES;
	memcpy(&s_ent[WPL_PRESETS], tmp, (size_t)m * sizeof tmp[0]);
	s_n = WPL_PRESETS + m;
	for (pl = 1; pl <= 2; pl++) {
		wpl_pl *P = &s_pl[pl - 1];
		int was = P->sel, idx = 0;
		for (k = 1; k < s_n; k++)
			if (!strcmp(s_ent[k].stem, keep[pl - 1])) idx = k;
		if (s_started && (was < WPL_PRESETS || idx > 0)) { P->sel = idx; continue; }
		wpl_pick(pl, idx);
	}
	s_started = 1;
	return s_n;
}

int wiiu_padlay_count(void) { wpl_default_init(); wpl_ent_init(); return s_n; }
const char *wiiu_padlay_name(int i)
{
	wpl_default_init();
	wpl_ent_init();
	return i >= 0 && i < s_n ? s_ent[i].name : "?";
}
int wiiu_padlay_sel(int pl) { return s_pl[wpl_pi(pl)].sel; }
void wiiu_padlay_choose(int pl, int i)
{
	if (i < 0 || i >= s_n) return;
	wpl_pick(pl, i);
}

int wiiu_padlay_bind(int pl, int ctl)
{
	if (ctl < 0 || ctl >= WPM_NCTL) return 0;
	{
		unsigned t = s_pl[wpl_pi(pl)].pre.player[0].ctl[ctl].target;
		return t <= 16 ? (int)t : 0;
	}
}
void wiiu_padlay_set_bind(int pl, int ctl, int target)
{
	WuiBind *b;
	if (ctl < 0 || ctl >= WPM_NCTL || target < 0 || target > 16) return;
	b = &s_pl[wpl_pi(pl)].pre.player[0].ctl[ctl];
	memset(b, 0, sizeof *b);
	b->target = (uint16_t)target;
}

static const uint8_t k_dpad[4] = { 5, 7, 8, 6 };
static const uint8_t k_face[4] = { 13, 15, 16, 14 };

int wiiu_padlay_stick(int pl, int s)
{
	const WuiStick *st = &s_pl[wpl_pi(pl)].pre.player[0].stick[s ? 1 : 0];
	int d = 1, f = 1, k;
	if (st->use != WUI_SU_FOUR) return WPL_STICK_OFF;
	for (k = 0; k < 4; k++) {
		if (st->four[k].target != k_dpad[k]) d = 0;
		if (st->four[k].target != k_face[k]) f = 0;
	}
	return d ? WPL_STICK_DPAD : f ? WPL_STICK_FACE : WPL_STICK_OFF;
}
void wiiu_padlay_set_stick(int pl, int s, int mode)
{
	WuiStick *st = &s_pl[wpl_pi(pl)].pre.player[0].stick[s ? 1 : 0];
	int k;
	if (mode == WPL_STICK_FACE && !s) return;
	memset(&st->axis, 0, sizeof st->axis);
	memset(st->four, 0, sizeof st->four);
	if (mode == WPL_STICK_OFF) { st->use = WUI_SU_OFF; return; }
	if (mode != WPL_STICK_DPAD && mode != WPL_STICK_FACE) return;
	st->use = WUI_SU_FOUR;
	for (k = 0; k < 4; k++) st->four[k].target = mode == WPL_STICK_DPAD ? k_dpad[k] : k_face[k];
}

void wiiu_padlay_swap_xo(int pl)
{
	wpl_swap_xo(&s_pl[wpl_pi(pl)].pre.player[0]);
}

void wiiu_padlay_reset(int pl)
{
	WuiPadPlayer *P = &s_pl[wpl_pi(pl)].pre.player[0];
	const WuiPadPlayer *D;
	int s;
	wpl_default_init();
	D = &s_def.player[0];
	memcpy(P->ctl, D->ctl, sizeof P->ctl);
	memcpy(P->dpadText, D->dpadText, sizeof P->dpadText);
	for (s = 0; s < 2; s++) {
		P->stick[s].use = D->stick[s].use;
		P->stick[s].axis = D->stick[s].axis;
		memcpy(P->stick[s].four, D->stick[s].four, sizeof P->stick[s].four);
	}
}

int wiiu_padlay_dirty(int pl)
{
	const wpl_pl *P = &s_pl[wpl_pi(pl)];
	return memcmp(&P->pre.player[0], &P->orig, sizeof P->orig) != 0;
}

static int wpl_stem_used(const char *stem)
{
	static char buf[WPL_FILE_MAX + 2];
	int k;
	for (k = WPL_PRESETS; k < s_n; k++)
		if (!strcmp(s_ent[k].stem, stem)) return 1;
	return wpl_fs_read(stem, buf) >= 0;
}

int wiiu_padlay_save(int pl, int as_new)
{
	wpl_pl *P = &s_pl[wpl_pi(pl)];
	static char text[WPL_FILE_MAX + 2];
	WuiPadPreset out;
	char stem[WPRT_STEM_MAX + 1];
	int n, idx = P->sel, fresh;
	wpl_default_init();
	fresh = as_new || idx < WPL_PRESETS || idx >= s_n || P->pre.readOnly;
	out = P->pre;
	if (fresh) {
		int k;
		if (s_n >= WPL_MAX_LAYOUTS) {
			SysPrintf("[padlay] refused: p%d, %d layout files is the most\n", pl, WPL_FILES);
			return -1;
		}
		for (k = 1; k < 1000; k++) {
			snprintf(stem, sizeof stem, "layout%d", k);
			if (!wpl_stem_used(stem)) break;
		}
		if (k >= 1000) { SysPrintf("[padlay] refused: p%d, no free layout name\n", pl); return -1; }
		out.readOnly = 0;
		snprintf(out.name, sizeof out.name, "Layout %d", k);
		if (out.players < 1) out.players = 1;
	} else {
		snprintf(stem, sizeof stem, "%s", s_ent[idx].stem);
	}
	n = wui_pad_serialize(&out, text, sizeof text);
	if (n < 0 || n > WPL_FILE_MAX) {
		SysPrintf("[padlay] refused: p%d '%s' cannot be written back intact\n", pl, stem);
		return -1;
	}
	if (wpl_fs_write(stem, text, n) != 0) {
		SysPrintf("[padlay] refused: p%d write of pads/%s.pad failed\n", pl, stem);
		return -1;
	}
	SysPrintf("[padlay] saved pads/%s.pad\n", stem);
	wiiu_sdscan_request();
	if (fresh) {
		snprintf(s_ent[s_n].stem, sizeof s_ent[s_n].stem, "%s", stem);
		snprintf(s_ent[s_n].name, sizeof s_ent[s_n].name, "%s", out.name);
		idx = s_n++;
	}
	P->pre = out;
	P->sel = idx;
	P->orig = P->pre.player[0];
	return idx;
}

void wiiu_padlay_close(void)
{
	int pl;
	if (!s_started) return;
	for (pl = 1; pl <= 2; pl++) {
		wpl_pl *P = &s_pl[pl - 1];
		wpm_table t;
		const char *stem;
		if (wiiu_padlay_dirty(pl) && wiiu_padlay_save(pl, 0) < 0)
			SysPrintf("[padlay] p%d: edits not saved, used for this session only\n", pl);
		wpm_compile(&P->pre.player[0], &t);
		stem = P->sel >= 0 && P->sel < s_n && !wiiu_padlay_dirty(pl) ? s_ent[P->sel].stem : "";
		wiiu_pad_layout_request(pl, &t, stem);
	}
}

int wiiu_padlay_boot(const char *stem, wpm_table *t)
{
	WuiPadPreset p;
	int k;
	if (!stem || !wprt_stem_ok(stem)) return -1;
	k = wpl_preset_by_stem(stem);
	if (k >= 0 && wpl_preset(k, &p) == 0) { wpm_compile(&p.player[0], t); return 0; }
	if (k >= 0) return -1;
	if (wpl_load(stem, &p) != 0) {
		SysPrintf("[padlay] boot: pads/%s.pad unreadable, Default\n", stem);
		return -1;
	}
	wpm_compile(&p.player[0], t);
	return 0;
}
