/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_CFG_H
#define WIIU_CFG_H

#ifdef __cplusplus
extern "C" {
#endif

#define WIIU_CFG_MAX   96
#define WIIU_CFG_NAMLEN 64
#define WIIU_CFG_VALLEN 32

typedef struct {
	char name[WIIU_CFG_NAMLEN];
	char val[WIIU_CFG_VALLEN];
} wiiu_cfg_ent;

int wiiu_cfg_parse_buf(wiiu_cfg_ent *t, int max,
		       const char *buf, int len);

void wiiu_cfg_load(void);
void wiiu_cfg_load_buf(const char *buf, int len);
void wiiu_cfg_reset(void);
const char *wiiu_cfg_get(const char *name);
int wiiu_cfg_has(const char *name);
int wiiu_cfg_int(const char *name, int dflt);

int wiiu_opt_allowed(const char *name);
int wiiu_opt_path_read_ok(const char *path);

int wiiu_cfg_truthy(const char *val);

enum { WIIU_SRC_DEFAULT = 0, WIIU_SRC_FILE = 1, WIIU_SRC_CONFIG = 2, WIIU_SRC_KILL = 3 };
const char *wiiu_src_name(int src);

int wiiu_gx2_parse(int swrender, const char *cfgval, int file_exists, int *src);
int wiiu_gx2hires_parse(const char *cfgval, int file_present, int file_val, int *src, int *refused);
int wiiu_gx2w_parse(int noworker, const char *cfgval, int file_ch, int *src);
int wiiu_gx2wcore_parse(int mode, int wsrc, const char *cfgval, int file_ch, int *src);

int wiiu_gx2_on(void);
int wiiu_gx2_on_ex(int *src);

#ifdef __cplusplus
}
#endif
#endif
