/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdio.h>
#include "wiiu_buildid.h"

#ifndef WS_GIT_REV
#define WS_GIT_REV "unknown"
#endif
#ifndef WS_GIT_DIRTY
#define WS_GIT_DIRTY 0
#endif
#ifndef WS_FLAGS_ID
#define WS_FLAGS_ID "unknown"
#endif
#ifndef WS_VERSION
#define WS_VERSION "?"
#endif
#ifndef WS_OPT
#define WS_OPT "?"
#endif

const char *wiiu_build_id(void)
{
	static char buf[96];
	if (!buf[0])
		snprintf(buf, sizeof buf, "%s%s flags=%s opt=%s", WS_GIT_REV,
			 WS_GIT_DIRTY ? "+d" : "", WS_FLAGS_ID, WS_OPT);
	return buf;
}

const char *wiiu_version(void)
{
	return WS_VERSION;
}
