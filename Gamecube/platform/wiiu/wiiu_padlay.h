/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_PADLAY_H
#define WIIU_PADLAY_H

#include "wiiu_padmap.h"

#ifdef __cplusplus
extern "C" {
#endif

int wiiu_padlay_boot(const char *stem, wpm_table *t);

void wiiu_pad_layout_request(int pl, const wpm_table *t, const char *stem);
const char *wiiu_pad_layout_stem(int pl);

#ifdef __cplusplus
}
#endif
#endif
