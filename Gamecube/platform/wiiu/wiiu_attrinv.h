/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_ATTRINV_H
#define WIIU_ATTRINV_H
#include <stdint.h>

#define ATTRINV_MAX_BYTES (64u << 20)
#define WEINV_CK_K 0x5A17C0DEu

static inline int attrinv_size(long long x, unsigned k, uint32_t *out)
{
	if (k == 0 || x <= 0) return 0;
	if (x > (long long)(ATTRINV_MAX_BYTES / k)) return 0;
	*out = (uint32_t)((uint32_t)x * k);
	return 1;
}

static inline uint32_t weinv_ck(uint32_t a0, uint32_t a1, uint32_t a2)
{
	return ~(a0 ^ a1 ^ a2 ^ WEINV_CK_K);
}

static inline int weinv_ok(uint32_t p, uint32_t s)
{
	if ((int32_t)s <= 0) return 0;
	if (p < 0x00010000u) return 0;
	if ((uint64_t)p + s > 0x100000000ull) return 0;
	return 1;
}
#endif
