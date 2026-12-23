/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

void wui_host_log(const char *line);

const char *wui_host_app_name(void);
const char *wui_host_version(void);

bool wui_host_output_suppressed(void);

#ifdef __cplusplus
}
#endif
