/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_OSDFRAME_H
#define WIIU_OSDFRAME_H
#include <stdint.h>

#define OSDF_NROWS   11
#define OSDF_VERSION 1
#define OSDF_SYNC    0xA5
#define OSDF_F_BUILD  1
#define OSDF_F_PSX    2
#define OSDF_F_TIME   3
#define OSDF_F_RSTATE 4
#define OSDF_F_SERIAL 5
#define OSDF_E_STATELOAD 1
#define OSDF_E_SETTINGS  2

static inline uint8_t osdf_crc8(const uint8_t *p, int n)
{
	uint8_t c = 0;
	while (n--) {
		c ^= *p++;
		for (int i = 0; i < 8; i++)
			c = (c & 0x80) ? (uint8_t)((c << 1) ^ 0x07) : (uint8_t)(c << 1);
	}
	return c;
}

static inline int osdf_field_for(uint32_t mark)
{
	static const uint8_t rot[8] = { OSDF_F_PSX, OSDF_F_TIME, OSDF_F_PSX, OSDF_F_RSTATE,
					OSDF_F_PSX, OSDF_F_TIME, OSDF_F_BUILD, OSDF_F_SERIAL };
	return rot[mark & 7];
}

static inline void osdf_encode(uint8_t out[OSDF_NROWS], uint32_t mark, int events, int field, uint32_t val)
{
	out[0] = OSDF_SYNC;
	out[1] = (uint8_t)((OSDF_VERSION << 4) | (events & 15));
	out[2] = (uint8_t)(mark >> 16); out[3] = (uint8_t)(mark >> 8); out[4] = (uint8_t)mark;
	out[5] = (uint8_t)field;
	out[6] = (uint8_t)(val >> 24); out[7] = (uint8_t)(val >> 16); out[8] = (uint8_t)(val >> 8); out[9] = (uint8_t)val;
	out[10] = osdf_crc8(out + 1, 9);
}

static inline uint32_t osdf_fnv1a(const char *s)
{
	uint32_t h = 2166136261u;
	while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
	return h;
}

static inline uint32_t osdf_hex8(const char *s)
{
	uint32_t v = 0; int n = 0;
	for (; n < 8; n++) {
		char c = s[n]; int d;
		if (c >= '0' && c <= '9') d = c - '0';
		else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
		else break;
		v = (v << 4) | (uint32_t)d;
	}
	return v;
}
#endif
