/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_MASK_SCAN_H
#define GX2_MASK_SCAN_H
#include <string.h>
#include <stdint.h>

static inline int gx2_mask_scan_ref(const unsigned short *vuw, int x0, int y0, int x1, int y1)
{
	for (int y = y0; y < y1; y++) {
		const unsigned short *r = vuw + y * 1024 + x0;
		for (int x = x0; x < x1; x++, r++)
			if (((const unsigned char *)r)[1] & 0x80) return 1;
	}
	return 0;
}

static inline int gx2_mask_scan_fast(const unsigned short *vuw, int x0, int y0, int x1, int y1)
{
	static const union { unsigned char b[4]; uint32_t u; } m = {{0, 0x80, 0, 0x80}};
	if (x1 <= x0) return 0;
	for (int y = y0; y < y1; y++) {
		const unsigned short *r = vuw + y * 1024 + x0;
		int n = x1 - x0;
		if ((uintptr_t)r & 2) {
			if (((const unsigned char *)r)[1] & 0x80) return 1;
			r++; n--;
		}
		uint32_t a0 = 0, a1 = 0, v0, v1;
		int k = n >> 1, i = 0;
		for (; i + 1 < k; i += 2) {
			memcpy(&v0, r + 2 * i, 4); memcpy(&v1, r + 2 * i + 2, 4);
			a0 |= v0; a1 |= v1;
		}
		if (i < k) { memcpy(&v0, r + 2 * i, 4); a0 |= v0; }
		if ((a0 | a1) & m.u) return 1;
		if ((n & 1) && (((const unsigned char *)(r + 2 * k))[1] & 0x80)) return 1;
	}
	return 0;
}
#endif
