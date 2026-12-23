/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdio.h>
#include "wiiu_paths.h"
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include "wiiu_cfg.h"

#ifdef __WIIU__
extern void SysPrintf(const char *fmt, ...);
#endif

static const char *const k_player_names[] = {
	"bios_sel.txt", "cpumode.txt", "gx2", "gx2intpres", "gx2swrender",
	"fps", "nocap", "menuscreen", "launchmode",
	"pad_seats.txt", "pad_p1", "pad_p2",
	"config.ini", "game.txt",
	NULL
};
static const char *const k_player_dirs[] = { "bios", "games", "states", "saves", NULL };

int wiiu_opt_allowed(const char *name)
{
	if (!name) return 0;
	for (int i = 0; k_player_names[i]; i++)
		if (name[0] == k_player_names[i][0] && !strcmp(name, k_player_names[i])) return 1;
	return 0;
}

#define WIIU_OPT_PREFIX WS_SD_ROOT "/"
int wiiu_opt_path_read_ok(const char *path)
{
	if (!path || strncmp(path, WIIU_OPT_PREFIX, sizeof WIIU_OPT_PREFIX - 1)) return 1;
	const char *r = path + sizeof WIIU_OPT_PREFIX - 1;
	const char *sl = strchr(r, '/');
	if (!sl) return !*r || wiiu_opt_allowed(r);
	for (int i = 0; k_player_dirs[i]; i++)
		if ((size_t)(sl - r) == strlen(k_player_dirs[i]) && !strncmp(r, k_player_dirs[i], sl - r)) return 1;
	return 0;
}

static wiiu_cfg_ent s_cfg[WIIU_CFG_MAX];
static int s_cfg_n;
static int s_cfg_state;

int wiiu_cfg_truthy(const char *v)
{
	if (!v || !*v) return 0;
	if (!strcmp(v, "0") || !strcasecmp(v, "off") ||
	    !strcasecmp(v, "false") || !strcasecmp(v, "no"))
		return 0;
	return 1;
}

static char *trim(char *s)
{
	while (isspace((unsigned char)*s)) s++;
	char *e = s + strlen(s);
	while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
	return s;
}

int wiiu_cfg_parse_buf(wiiu_cfg_ent *t, int max, const char *buf, int len)
{
	int n = 0, i = 0;
	while (i < len && n < max) {
		int e = i;
		while (e < len && buf[e] != '\n') e++;
		char line[160];
		int l = e - i;
		if (l >= (int)sizeof line) l = (int)sizeof line - 1;
		memcpy(line, buf + i, l);
		line[l] = 0;
		i = e + 1;
		char *s = trim(line);
		if (!*s || *s == '#' || *s == ';') continue;
		char *hash = strpbrk(s, "#;");
		if (hash) { *hash = 0; s = trim(s); }
		if (!*s) continue;
		char *eq = strchr(s, '=');
		const char *val = "1";
		if (eq) { *eq = 0; val = trim(eq + 1); }
		char *nm = trim(s);
		if (!*nm) continue;
		snprintf(t[n].name, sizeof t[n].name, "%s", nm);
		snprintf(t[n].val, sizeof t[n].val, "%s", val);
		n++;
	}
	return n;
}

static const wiiu_cfg_ent *find(const char *name)
{
	for (int i = 0; i < s_cfg_n; i++)
		if (!strcmp(s_cfg[i].name, name)) return &s_cfg[i];
	return NULL;
}

void wiiu_cfg_reset(void)
{
	s_cfg_n = 0;
	s_cfg_state = 0;
}

static void digest(void)
{
	char act[384];
	int a = 0;
	for (int i = 0; i < s_cfg_n && a < (int)sizeof act - 80; i++)
		if (wiiu_cfg_truthy(s_cfg[i].val))
			a += snprintf(act + a, sizeof act - a, " %s=%s",
				      s_cfg[i].name, s_cfg[i].val);
#ifdef __WIIU__
	SysPrintf("[cfg] %d entr%s, active:%s\n", s_cfg_n,
		  s_cfg_n == 1 ? "y" : "ies", a ? act : " (none)");
#endif
}

void wiiu_cfg_load_buf(const char *buf, int len)
{
	s_cfg_n = wiiu_cfg_parse_buf(s_cfg, WIIU_CFG_MAX, buf, len);
	{ int k = 0;
	  for (int i = 0; i < s_cfg_n; i++)
		if (wiiu_opt_allowed(s_cfg[i].name)) s_cfg[k++] = s_cfg[i];
	  s_cfg_n = k; }
	s_cfg_state = 1;
	digest();
}

void wiiu_cfg_load(void)
{
	if (s_cfg_state) return;
	s_cfg_state = -1;
	FILE *f = fopen(WS_SD_ROOT "/config.ini", "r");
	if (!f) return;
	static char buf[8192];
	int len = (int)fread(buf, 1, sizeof buf - 1, f);
	fclose(f);
	if (len <= 0) return;
	buf[len] = 0;
	wiiu_cfg_load_buf(buf, len);
}

const char *wiiu_cfg_get(const char *name)
{
	wiiu_cfg_load();
	const wiiu_cfg_ent *e = find(name);
	return e ? e->val : NULL;
}

int wiiu_cfg_has(const char *name)
{
	if (!wiiu_opt_allowed(name)) return 0;
	const char *v = wiiu_cfg_get(name);
	if (v) return wiiu_cfg_truthy(v);
#ifdef __WIIU__
	extern int wiiu_sd_has(const char *);
	return wiiu_sd_has(name);
#else
	return 0;
#endif
}

int wiiu_cfg_int(const char *name, int dflt)
{
	const char *v = wiiu_cfg_get(name);
	if (!v) return dflt;
	int r;
	return sscanf(v, "%d", &r) == 1 ? r : dflt;
}

const char *wiiu_src_name(int src)
{
	switch (src) {
	case WIIU_SRC_FILE:   return "file";
	case WIIU_SRC_CONFIG: return "config";
	case WIIU_SRC_KILL:   return "kill";
	default:              return "default";
	}
}

static void set_src(int *src, int v) { if (src) *src = v; }

int wiiu_gx2_parse(int swrender, const char *cfgval, int file_exists, int *src)
{
	if (swrender) { set_src(src, WIIU_SRC_KILL); return 0; }
	if (cfgval) { set_src(src, WIIU_SRC_CONFIG); return wiiu_cfg_truthy(cfgval); }
	if (file_exists) { set_src(src, WIIU_SRC_FILE); return 1; }
	set_src(src, WIIU_SRC_DEFAULT);
	return 1;
}

int wiiu_gx2hires_parse(const char *cfgval, int file_present, int file_val, int *src, int *refused)
{
	int v;
	if (refused) *refused = 0;
	if (cfgval) { set_src(src, WIIU_SRC_CONFIG); v = 0; sscanf(cfgval, "%d", &v); }
	else if (file_present) { set_src(src, WIIU_SRC_FILE); v = file_val; }
	else { set_src(src, WIIU_SRC_DEFAULT); return 4; }
	if (v == 1 || v == 2 || v == 4) return v;
	if (refused) *refused = 1;
	return 1;
}

int wiiu_gx2w_parse(int noworker, const char *cfgval, int file_ch, int *src)
{
	if (noworker) { set_src(src, WIIU_SRC_KILL); return 0; }
	if (cfgval) {
		set_src(src, WIIU_SRC_CONFIG);
		if (!*cfgval) return 1;
		if (!wiiu_cfg_truthy(cfgval)) return 0;
		return cfgval[0] == '2' ? 2 : cfgval[0] == '3' ? 3 : 1;
	}
	if (file_ch != -2) {
		set_src(src, WIIU_SRC_FILE);
		return file_ch == '0' ? 0 : file_ch == '2' ? 2 : file_ch == '3' ? 3 : 1;
	}
	set_src(src, WIIU_SRC_DEFAULT);
	return 3;
}

int wiiu_gx2wcore_parse(int mode, int wsrc, const char *cfgval, int file_ch, int *src)
{
	if (cfgval) { set_src(src, WIIU_SRC_CONFIG); return cfgval[0] == '2' ? 2 : 0; }
	if (file_ch != -2) { set_src(src, WIIU_SRC_FILE); return file_ch == '2' ? 2 : 0; }
	set_src(src, WIIU_SRC_DEFAULT);
	return (mode == 3 && wsrc == WIIU_SRC_DEFAULT) ? 0 : 2;
}

#ifdef __WIIU__
extern int wiiu_sd_has(const char *);
#endif

int wiiu_gx2_on_ex(int *src)
{
	int sw = wiiu_cfg_has("gx2swrender");
	const char *cv = wiiu_cfg_get("gx2");
	int file = 0;
#ifdef __WIIU__
	if (!cv && src) file = wiiu_sd_has("gx2");
#endif
	return wiiu_gx2_parse(sw, cv, file, src);
}

int wiiu_gx2_on(void) { return wiiu_gx2_on_ex(NULL); }
