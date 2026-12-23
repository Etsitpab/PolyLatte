/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef SOFT_GDITHER_H
#define SOFT_GDITHER_H
#include <stdint.h>

static inline uint32_t soft_gd_ch(int32_t v, uint32_t c)
{
	const int32_t over = (int32_t)(((uint32_t)255 - (uint32_t)v) | (uint32_t)v) >> 31;
	const uint32_t x = ((uint32_t)v & ~(uint32_t)over) | (255u & (uint32_t)over);
	uint32_t res = (x + 7u - c) >> 3;
	return res - (res >> 5);
}

static inline void soft_gd_put16(unsigned short *p, uint32_t v)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
	*p = __builtin_bswap16((uint16_t)v);
#else
	*p = (uint16_t)v;
#endif
}
static inline void soft_gd_put32(unsigned short *p, uint32_t lo_pix, uint32_t hi_pix)
{
	uint32_t w = (lo_pix & 0xffff) | (hi_pix << 16);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
	*(uint32_t *)p = __builtin_bswap32(w);
#else
	*(uint32_t *)p = w;
#endif
}

static inline void soft_gd_row(unsigned short *row, int i, int xmin, int xmax,
                               int32_t cR1, int32_t cG1, int32_t cB1,
                               int32_t difR, int32_t difG, int32_t difB,
                               uint32_t sM, const unsigned char *dtab)
{
	const unsigned char *dt = dtab + ((i & 3) << 2);
	int j = xmin;
	if (xmax >= xmin) {
		const int64_t n = xmax - xmin;
		const int64_t eR = (int64_t)cR1 + n * difR, eG = (int64_t)cG1 + n * difG, eB = (int64_t)cB1 + n * difB;
#define SOFT_GD_IN(a, e) ((a) >= 0 && ((a) >> 16) <= 248 && (e) >= 0 && ((e) >> 16) <= 248)
		if (SOFT_GD_IN(cR1, eR) && SOFT_GD_IN(cG1, eG) && SOFT_GD_IN(cB1, eB)) {
#undef SOFT_GD_IN
#ifdef SOFT_GD_FASTCOUNT
			SOFT_GD_FASTCOUNT++;
#endif
			const uint32_t K0 = (7u - dt[0]) << 16, K1 = (7u - dt[1]) << 16, K2 = (7u - dt[2]) << 16, K3 = (7u - dt[3]) << 16;
			uint32_t r = (uint32_t)cR1, g = (uint32_t)cG1, b = (uint32_t)cB1;
			const uint32_t dr = (uint32_t)difR, dg = (uint32_t)difG, db = (uint32_t)difB;
#define SOFT_GD_FP(K) ((((r + (K)) >> 9) & 0x7c00) | (((g + (K)) >> 14) & 0x03e0) | (((b + (K)) >> 19) & 0x001f) | sM)
#define SOFT_GD_KQ(q) ((q) == 0 ? K0 : (q) == 1 ? K1 : (q) == 2 ? K2 : K3)
			if (j & 1) {
				soft_gd_put16(&row[j], SOFT_GD_FP(SOFT_GD_KQ(j & 3)));
				r += dr; g += dg; b += db; j++;
			}
			for (; j + 1 <= xmax; j += 2) {
				const uint32_t Ka = (j & 2) ? K2 : K0, Kb = (j & 2) ? K3 : K1;
				const uint32_t pa = SOFT_GD_FP(Ka);
				r += dr; g += dg; b += db;
				const uint32_t pb = SOFT_GD_FP(Kb);
				r += dr; g += dg; b += db;
				soft_gd_put32(&row[j], pa, pb);
			}
			if (j <= xmax)
				soft_gd_put16(&row[j], SOFT_GD_FP(SOFT_GD_KQ(j & 3)));
#undef SOFT_GD_FP
#undef SOFT_GD_KQ
			return;
		}
	}
#define SOFT_GD_PIX(c) ((soft_gd_ch(cR1 >> 16, (c)) << 10) | (soft_gd_ch(cG1 >> 16, (c)) << 5) | soft_gd_ch(cB1 >> 16, (c)) | sM)
	if (j <= xmax && (j & 1)) {
		soft_gd_put16(&row[j], SOFT_GD_PIX(dt[j & 3]));
		cR1 += difR; cG1 += difG; cB1 += difB; j++;
	}
	for (; j + 1 <= xmax; j += 2) {
		uint32_t a, b;
		a = SOFT_GD_PIX(dt[j & 3]);
		cR1 += difR; cG1 += difG; cB1 += difB;
		b = SOFT_GD_PIX(dt[(j + 1) & 3]);
		cR1 += difR; cG1 += difG; cB1 += difB;
		soft_gd_put32(&row[j], a, b);
	}
	if (j <= xmax)
		soft_gd_put16(&row[j], SOFT_GD_PIX(dt[j & 3]));
#undef SOFT_GD_PIX
}

static inline uint32_t soft_gd_get16(const unsigned short *p)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__ && defined(__PPC__)
	uint32_t v;
	__asm__ ("lhbrx %0,%y1" : "=r"(v) : "Z"(*p));
	return v;
#elif defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
	return __builtin_bswap16(*p);
#else
	return *p;
#endif
}

static inline void soft_gd_row_g(unsigned short *row, int i, int xmin, int xmax,
                                 int32_t cR1, int32_t cG1, int32_t cB1,
                                 int32_t difR, int32_t difG, int32_t difB,
                                 uint32_t sM, const unsigned char *dtab,
                                 const int semi, const int abr, const int cm)
{
	const unsigned char *dt = dtab + ((i & 3) << 2);
	for (int j = xmin; j <= xmax; j++) {
		const int32_t m1 = cB1 >> 16, m2 = cG1 >> 16, m3 = cR1 >> 16;
		int32_t r, g, b;
		uint32_t d = 0, c;
		cR1 += difR; cG1 += difG; cB1 += difB;
		if (cm || semi) d = soft_gd_get16(&row[j]);
		if (cm && (d & 0x8000)) continue;
		if (semi) {
			r = (int32_t)(d & 0x1f) << 3;
			b = (int32_t)((d >> 5) & 0x1f) << 3;
			g = (int32_t)((d >> 10) & 0x1f) << 3;
			if (abr == 0) { r = (r >> 1) + (m1 >> 1); b = (b >> 1) + (m2 >> 1); g = (g >> 1) + (m3 >> 1); }
			else if (abr == 1) { r += m1; b += m2; g += m3; }
			else if (abr == 2) {
				r -= m1; b -= m2; g -= m3;
				if (r & 0x80000000) r = 0;
				if (b & 0x80000000) b = 0;
				if (g & 0x80000000) g = 0;
			}
			else { r += (m1 >> 2); b += (m2 >> 2); g += (m3 >> 2); }
		} else { r = m1; b = m2; g = m3; }
		c = dt[j & 3];
		soft_gd_put16(&row[j], (soft_gd_ch(g, c) << 10) | (soft_gd_ch(b, c) << 5) | soft_gd_ch(r, c) | sM);
	}
}

static inline void soft_gd_row_any(unsigned short *row, int i, int xmin, int xmax,
                                   int32_t cR1, int32_t cG1, int32_t cB1,
                                   int32_t difR, int32_t difG, int32_t difB,
                                   uint32_t sM, const unsigned char *dtab, int semi, int abr, int cm)
{
#define SOFT_GD_G(S, A, C) soft_gd_row_g(row, i, xmin, xmax, cR1, cG1, cB1, difR, difG, difB, sM, dtab, S, A, C)
	if (!semi) {
		if (!cm) soft_gd_row(row, i, xmin, xmax, cR1, cG1, cB1, difR, difG, difB, sM, dtab);
		else SOFT_GD_G(0, 0, 1);
		return;
	}
	switch (abr & 3) {
	case 0: if (cm) SOFT_GD_G(1, 0, 1); else SOFT_GD_G(1, 0, 0); break;
	case 1: if (cm) SOFT_GD_G(1, 1, 1); else SOFT_GD_G(1, 1, 0); break;
	case 2: if (cm) SOFT_GD_G(1, 2, 1); else SOFT_GD_G(1, 2, 0); break;
	default: if (cm) SOFT_GD_G(1, 3, 1); else SOFT_GD_G(1, 3, 0); break;
	}
#undef SOFT_GD_G
}
#endif
