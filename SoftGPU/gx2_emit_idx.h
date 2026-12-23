/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_EMIT_IDX_H
#define GX2_EMIT_IDX_H

#include <stdint.h>

static void gx2_emit_idx_ix(uint16_t *ix, const float *xy,
                            int v, int nv, int swsplit)
{
	if (nv == 3) {
		ix[0]=v; ix[1]=v+1; ix[2]=v+2;
	} else if (swsplit) {
		ix[0]=v; ix[1]=v+1; ix[2]=v+2;
		ix[3]=v+1; ix[4]=v+3; ix[5]=v+2;
	} else {
		const float *xs = xy + v * 2;
		const float *ys = xs + 1;
		float ax, ay, s0, s2, t0, t2, dx, e1, e2, e3, pr;
		int nz13, nz02, in, ok13, ok02;
		#define GX2_DART_INSIDE(px, py, ax, ay, bx, by, cx, cy) ( \
			dx = (bx-ax)*(cy-ay)-(by-ay)*(cx-ax), \
			e1 = (bx-ax)*(py-ay)-(by-ay)*(px-ax), \
			e2 = (cx-bx)*(py-by)-(cy-by)*(px-bx), \
			e3 = (ax-cx)*(py-cy)-(ay-cy)*(px-cx), \
			dx != 0.0f && \
			(dx > 0.0f ? (e1 > 0.0f && e2 > 0.0f && e3 > 0.0f) \
			           : (e1 < 0.0f && e2 < 0.0f && e3 < 0.0f)))
		in = 0;
		if (GX2_DART_INSIDE(xs[0], ys[0], xs[2], ys[2], xs[4], ys[4], xs[6], ys[6])) in = 1;
		else if (GX2_DART_INSIDE(xs[2], ys[2], xs[4], ys[4], xs[6], ys[6], xs[0], ys[0])) in = 2;
		else if (GX2_DART_INSIDE(xs[4], ys[4], xs[6], ys[6], xs[0], ys[0], xs[2], ys[2])) in = 3;
		else if (GX2_DART_INSIDE(xs[6], ys[6], xs[0], ys[0], xs[2], ys[2], xs[4], ys[4])) in = 4;
		if (in) {
			int sv[4] = {0,1,2,3}, la[4], ra[4], p[4];
			int lsec, rsec, np, i;
			int64_t w1, w2, t;
			float sx[4], sy[4], qx[4], qy[4], sA, sB;
			for (i = 0; i < 4; i++) { sx[i]=xs[i*2]; sy[i]=ys[i*2]; }
			#define DART_SWAP(a,b) if (sy[sv[a]] > sy[sv[b]]) \
				{ int s_=sv[a]; sv[a]=sv[b]; sv[b]=s_; }
			DART_SWAP(0,1); DART_SWAP(0,2); DART_SWAP(0,3);
			DART_SWAP(1,2); DART_SWAP(1,3); DART_SWAP(2,3);
			#define DART_LNG(j, k, base) ( \
				t = (int64_t)(sy[sv[j]] - sy[sv[base]]) * 65536 / \
				    ((sy[sv[k]] - sy[sv[base]]) ? \
				     (int)(sy[sv[k]] - sy[sv[base]]) : 1), \
				t * (int64_t)(sx[sv[k]] - sx[sv[base]]) + \
				((int64_t)(sx[sv[base]] - sx[sv[j]]) * 65536))
			w1 = DART_LNG(1, 3, 0);
			w2 = DART_LNG(2, 3, 0);
			if (w1 < 0) {
				if (w2 < 0) {
					la[0]=3; la[1]=0; lsec=1;
					if (DART_LNG(1, 2, 0) >= 0) {
						ra[0]=3; ra[1]=2; ra[2]=0; rsec=2;
					} else if (DART_LNG(2, 3, 1) >= 0) {
						ra[0]=3; ra[1]=1; ra[2]=0; rsec=2;
					} else {
						ra[0]=3; ra[1]=2; ra[2]=1; ra[3]=0; rsec=3;
					}
				} else {
					la[0]=3; la[1]=2; la[2]=0; lsec=2;
					ra[0]=3; ra[1]=1; ra[2]=0; rsec=2;
				}
			} else {
				if (w2 < 0) {
					la[0]=3; la[1]=1; la[2]=0; lsec=2;
					ra[0]=3; ra[1]=2; ra[2]=0; rsec=2;
				} else {
					ra[0]=3; ra[1]=0; rsec=1;
					if (DART_LNG(1, 2, 0) < 0) {
						la[0]=3; la[1]=2; la[2]=0; lsec=2;
					} else if (DART_LNG(2, 3, 1) < 0) {
						la[0]=3; la[1]=1; la[2]=0; lsec=2;
					} else {
						la[0]=3; la[1]=2; la[2]=1; la[3]=0; lsec=3;
					}
				}
			}
			np = 0;
			p[np++] = sv[0];
			for (i = lsec-1; i >= 1; i--) p[np++] = sv[la[i]];
			p[np++] = sv[3];
			for (i = 1; i <= rsec-1; i++) p[np++] = sv[ra[i]];
			for (i = 0; i < np; i++) { qx[i]=sx[p[i]]; qy[i]=sy[p[i]]; }
			if (np == 3) {
				ix[0]=v+p[0]; ix[1]=v+p[1]; ix[2]=v+p[2];
				ix[3]=v+p[0]; ix[4]=v+p[1]; ix[5]=v+(in-1);
				return;
			}
			sA = (qx[2]-qx[0]) * (qy[1]-qy[0]) -
			     (qy[2]-qy[0]) * (qx[1]-qx[0]);
			sB = (qx[2]-qx[0]) * (qy[3]-qy[0]) -
			     (qy[2]-qy[0]) * (qx[3]-qx[0]);
			if (sA * sB < 0.0f) {
				ix[0]=v+p[0]; ix[1]=v+p[1]; ix[2]=v+p[2];
				ix[3]=v+p[0]; ix[4]=v+p[2]; ix[5]=v+p[3];
			} else {
				ix[0]=v+p[0]; ix[1]=v+p[1]; ix[2]=v+p[3];
				ix[3]=v+p[1]; ix[4]=v+p[3]; ix[5]=v+p[2];
			}
			return;
		}
		ax = xs[3 * 2] - xs[1 * 2];
		ay = ys[3 * 2] - ys[1 * 2];
		nz13 = (ax != 0.0f || ay != 0.0f);
		s0 = ax * (ys[0] - ys[1 * 2]) - ay * (xs[0] - xs[1 * 2]);
		s2 = ax * (ys[2 * 2] - ys[1 * 2]) - ay * (xs[2 * 2] - xs[1 * 2]);
		ax = xs[2 * 2] - xs[0];
		ay = ys[2 * 2] - ys[0];
		nz02 = (ax != 0.0f || ay != 0.0f);
		t0 = ax * (ys[1 * 2] - ys[0]) - ay * (xs[1 * 2] - xs[0]);
		t2 = ax * (ys[3 * 2] - ys[0]) - ay * (xs[3 * 2] - xs[0]);
		#define GX2_CHORD_WITHIN(p, a, b) ( \
			pr = (xs[p*2]-xs[a*2])*(xs[b*2]-xs[a*2]) + \
			     (ys[p*2]-ys[a*2])*(ys[b*2]-ys[a*2]), \
			pr >= 0.0f && \
			pr <= (xs[b*2]-xs[a*2])*(xs[b*2]-xs[a*2]) + \
			      (ys[b*2]-ys[a*2])*(ys[b*2]-ys[a*2]))
		ok13 = ok02 = 1;
		if (s0 == 0.0f) ok13 = GX2_CHORD_WITHIN(0, 1, 3);
		if (ok13 && s2 == 0.0f) ok13 = GX2_CHORD_WITHIN(2, 1, 3);
		if (t0 == 0.0f) ok02 = GX2_CHORD_WITHIN(1, 0, 2);
		if (ok02 && t2 == 0.0f) ok02 = GX2_CHORD_WITHIN(3, 0, 2);
		if (s0 * s2 < 0 ||
		    (s0 * s2 == 0 && nz13 && t0 * t2 >= 0 && ok13)) {
			ix[0]=v; ix[1]=v+1; ix[2]=v+3;
			ix[3]=v+1; ix[4]=v+3; ix[5]=v+2;
		} else if (t0 * t2 < 0 || (t0 * t2 == 0 && nz02 && ok02)) {
			ix[0]=v; ix[1]=v+1; ix[2]=v+2;
			ix[3]=v;   ix[4]=v+2; ix[5]=v+3;
		} else {
			ix[0]=v; ix[1]=v+1; ix[2]=v+2;
			ix[3]=v+1; ix[4]=v+2; ix[5]=v+3;
		}
	}
}
#endif
