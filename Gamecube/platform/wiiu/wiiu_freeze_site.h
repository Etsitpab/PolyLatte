/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_FREEZE_SITE_H
#define WIIU_FREEZE_SITE_H

enum {
	FS_SITE_NONE      = 0,
	FS_SITE_CD_SEEK   = 1,
	FS_SITE_CD_READ   = 2,
	FS_SITE_CD_OPEN   = 3,
	FS_SITE_CD_CLOSE  = 4,
	FS_SITE_FLAG_RM   = 5,
	FS_SITE_FLAG_IO   = 6,
	FS_SITE_DIRENUM   = 7,
	FS_SITE_SHOT      = 8,
	FS_SITE_AUDCAP    = 9,
	FS_SITE_SAVEIO    = 10,
	FS_SITE_MISC      = 11,
};

#ifdef __cplusplus
extern "C" {
#endif
extern volatile int wiiu_freeze_site;
#ifdef __cplusplus
}
#endif

#ifdef __WIIU__
#define FS_TAG_SET(id) (wiiu_freeze_site = (id))
#define FS_TAG_CLR()   (wiiu_freeze_site = FS_SITE_NONE)
#else
#define FS_TAG_SET(id) ((void)0)
#define FS_TAG_CLR()   ((void)0)
#endif

#endif
