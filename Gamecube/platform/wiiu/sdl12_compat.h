/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_SDL12_COMPAT_H
#define WIIU_SDL12_COMPAT_H

#include <SDL2/SDL.h>

#define DEVLOG(...) ((void)0)

#ifdef __cplusplus
extern "C" {
#endif

#ifndef SDL_INIT_NOPARACHUTE
#define SDL_INIT_NOPARACHUTE 0
#endif

#ifndef SDL_HWSURFACE
#define SDL_HWSURFACE 0
#endif

#ifndef SDL_SWSURFACE
#define SDL_SWSURFACE 0
#endif

#ifndef SDL_ANYFORMAT
#define SDL_ANYFORMAT 0
#endif

#ifndef SDL_HWPALETTE
#define SDL_HWPALETTE 0
#endif

#ifndef SDL_DOUBLEBUF
#define SDL_DOUBLEBUF 0
#endif

#ifndef SDL_FULLSCREEN
#define SDL_FULLSCREEN SDL_WINDOW_FULLSCREEN
#endif

#ifndef SDL_RESIZABLE
#define SDL_RESIZABLE SDL_WINDOW_RESIZABLE
#endif

#ifndef SDL_NOFRAME
#define SDL_NOFRAME SDL_WINDOW_BORDERLESS
#endif

#ifndef SDL_OPENGL
#define SDL_OPENGL SDL_WINDOW_OPENGL
#endif

#ifndef SDL_ACTIVEEVENT
#define SDL_ACTIVEEVENT 0x01
#endif

#ifndef SDL_VIDEORESIZE
#define SDL_VIDEORESIZE 0x11
#endif

#ifndef SDL_VIDEOEXPOSE
#define SDL_VIDEOEXPOSE 0x12
#endif

#define SDL_CD_STUBS 1

typedef struct SDL_CD SDL_CD;

typedef enum {
	SDL_TRAYEMPTY,
	SDL_STOPPED,
	SDL_PLAYING,
	SDL_PAUSED,
	SDL_ERROR = -1
} CDstatus;

static inline int SDL_CDNumDrives(void) { return 0; }
static inline const char *SDL_CDName(int drive) { (void)drive; return ""; }
static inline SDL_CD *SDL_CDOpen(int drive) { (void)drive; return NULL; }
static inline CDstatus SDL_CDStatus(SDL_CD *cdrom) { (void)cdrom; return SDL_ERROR; }
static inline int SDL_CDClose(SDL_CD *cdrom) { (void)cdrom; return 0; }
static inline int SDL_CDPlay(SDL_CD *cdrom, int start, int len) { (void)cdrom; (void)start; (void)len; return -1; }
static inline int SDL_CDPause(SDL_CD *cdrom) { (void)cdrom; return -1; }
static inline int SDL_CDResume(SDL_CD *cdrom) { (void)cdrom; return -1; }
static inline int SDL_CDStop(SDL_CD *cdrom) { (void)cdrom; return -1; }
static inline int SDL_CDEject(SDL_CD *cdrom) { (void)cdrom; return -1; }

#ifdef __cplusplus
}
#endif

#endif
