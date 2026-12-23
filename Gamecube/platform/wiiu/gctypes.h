/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_GCTYPES_H
#define WIIU_GCTYPES_H

#include <stdint.h>

typedef uint8_t  u8;
typedef int8_t   s8;
typedef uint16_t u16;
typedef int16_t  s16;
typedef uint32_t u32;
typedef int32_t  s32;
typedef uint64_t u64;
typedef int64_t  s64;

typedef volatile uint8_t  vu8;
typedef volatile int8_t   vs8;
typedef volatile uint16_t vu16;
typedef volatile int16_t  vs16;
typedef volatile uint32_t vu32;
typedef volatile int32_t  vs32;
typedef volatile uint64_t vu64;
typedef volatile int64_t  vs64;

typedef float  f32;
typedef double f64;

typedef volatile float  vf32;
typedef volatile double vf64;

#ifndef BOOL
#define BOOL int
#endif

#ifndef TRUE
#define TRUE 1
#endif

#ifndef FALSE
#define FALSE 0
#endif

#ifndef NULL
#define NULL ((void *)0)
#endif

#endif
