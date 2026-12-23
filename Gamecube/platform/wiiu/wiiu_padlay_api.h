/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_PADLAY_API_H
#define WIIU_PADLAY_API_H

#ifdef __cplusplus
extern "C" {
#endif

#define WPL_MAX_LAYOUTS 16
#define WPL_PRESETS 2

enum { WPL_STICK_OFF = 0, WPL_STICK_DPAD = 1, WPL_STICK_FACE = 2 };

int  wiiu_padlay_open(void);
int  wiiu_padlay_count(void);
const char *wiiu_padlay_name(int i);
int  wiiu_padlay_sel(int pl);
void wiiu_padlay_choose(int pl, int i);

int  wiiu_padlay_bind(int pl, int ctl);
void wiiu_padlay_set_bind(int pl, int ctl, int target);
int  wiiu_padlay_stick(int pl, int s);
void wiiu_padlay_set_stick(int pl, int s, int mode);
void wiiu_padlay_swap_xo(int pl);
void wiiu_padlay_reset(int pl);
int  wiiu_padlay_dirty(int pl);
int  wiiu_padlay_save(int pl, int as_new);
void wiiu_padlay_close(void);
void wiiu_pad_settings_flush(void);

const char *wiiu_psx_label(int target);
const char *wiiu_ctl_label(int ctl);

#ifdef __cplusplus
}
#endif
#endif
