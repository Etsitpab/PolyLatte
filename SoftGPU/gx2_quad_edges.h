/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_QUAD_EDGES_H
#define GX2_QUAD_EDGES_H

static int gx2_edge_pack(float *o, int x0, int y0, int x1, int y1,
                         int u0, int v0, int u1, int v1)
{
	int h = y1 - y0;
	if (h <= 0) {
		for (int k = 0; k < 8; k++) o[k] = 0.0f;
		return 1;
	}
	if (y0 < -2048 || y1 > 2047 || x0 > 30000 || x0 < -30000 ||
	    u0 < 0 || u0 > 255 || v0 < 0 || v0 > 255)
		return 0;
	long long dxd = (((long long)x1 - x0) << 16) / h;
	long long dud = (((long long)u1 - u0) << 16) / h;
	long long dvd = (((long long)v1 - v0) << 16) / h;
	int32_t d32 = (int32_t)dxd;
	if (dud > 0x7fffffffLL || dud < -0x80000000LL ||
	    dvd > 0x7fffffffLL || dvd < -0x80000000LL)
		return 0;
	if (dud > 0xffffff || dud < -0xffffff ||
	    dvd > 0xffffff || dvd < -0xffffff)
		return 0;
	o[0] = (float)x0;
	o[1] = (float)((y0 + 2048) * 4096 + (y1 + 2048));
	o[2] = (float)(d32 >> 8);
	o[3] = (float)(d32 & 255);
	o[4] = (float)(u0 << 16);
	o[5] = (float)(v0 << 16);
	o[6] = (float)(int32_t)dud;
	o[7] = (float)(int32_t)dvd;
	return 1;
}
static int gx2_quad_edges_i(const short *xs, const short *ys,
                            const int *us, const int *vs,
                            const uint32_t *cs, float *qd, float *qs)
{
	int s[4] = {0, 1, 2, 3};
	if (ys[s[0]] > ys[s[1]]) { int t = s[0]; s[0] = s[1]; s[1] = t; }
	if (ys[s[0]] > ys[s[2]]) { int t = s[0]; s[0] = s[2]; s[2] = t; }
	if (ys[s[0]] > ys[s[3]]) { int t = s[0]; s[0] = s[3]; s[3] = t; }
	if (ys[s[1]] > ys[s[2]]) { int t = s[1]; s[1] = s[2]; s[2] = t; }
	if (ys[s[1]] > ys[s[3]]) { int t = s[1]; s[1] = s[3]; s[3] = t; }
	if (ys[s[2]] > ys[s[3]]) { int t = s[2]; s[2] = s[3]; s[3] = t; }
	if (ys[s[0]] == ys[s[3]]) return 0;

	const short *X = xs, *Y = ys;
	const int *U = us, *V = vs;
	int v1 = s[0], v2 = s[1], v3 = s[2], v4 = s[3];
	int height = Y[v4] - Y[v1]; if (!height) height = 1;
	int width  = X[v4] - X[v1];
	int longest1 = (((Y[v2]-Y[v1]) << 16) / height) * width +
	               ((X[v1]-X[v2]) << 16);
	int longest2 = (((Y[v3]-Y[v1]) << 16) / height) * width +
	               ((X[v1]-X[v3]) << 16);
	int la[4], ra[4], ln, rn;
	if (longest1 < 0) {
		if (longest2 < 0) {
			la[0]=v4; la[1]=v1; ln=2;
			height = Y[v3]-Y[v1]; if (!height) height=1;
			longest1 = (((Y[v2]-Y[v1])<<16)/height) *
			           (X[v3]-X[v1]) + ((X[v1]-X[v2])<<16);
			if (longest1 >= 0) {
				ra[0]=v4; ra[1]=v3; ra[2]=v1; rn=3;
			} else {
				height = Y[v4]-Y[v2]; if (!height) height=1;
				longest1 = (((Y[v3]-Y[v2])<<16)/height) *
				           (X[v4]-X[v2]) + ((X[v2]-X[v3])<<16);
				if (longest1 >= 0) {
					ra[0]=v4; ra[1]=v2; ra[2]=v1; rn=3;
				} else {
					ra[0]=v4; ra[1]=v3; ra[2]=v2;
					ra[3]=v1; rn=4;
				}
			}
		} else {
			la[0]=v4; la[1]=v3; la[2]=v1; ln=3;
			ra[0]=v4; ra[1]=v2; ra[2]=v1; rn=3;
		}
	} else {
		if (longest2 < 0) {
			la[0]=v4; la[1]=v2; la[2]=v1; ln=3;
			ra[0]=v4; ra[1]=v3; ra[2]=v1; rn=3;
		} else {
			ra[0]=v4; ra[1]=v1; rn=2;
			height = Y[v3]-Y[v1]; if (!height) height=1;
			longest1 = (((Y[v2]-Y[v1])<<16)/height) *
			           (X[v3]-X[v1]) + ((X[v1]-X[v2])<<16);
			if (longest1 < 0) {
				la[0]=v4; la[1]=v3; la[2]=v1; ln=3;
			} else {
				height = Y[v4]-Y[v2]; if (!height) height=1;
				longest1 = (((Y[v3]-Y[v2])<<16)/height) *
				           (X[v4]-X[v2]) + ((X[v2]-X[v3])<<16);
				if (longest1 < 0) {
					la[0]=v4; la[1]=v2; la[2]=v1; ln=3;
				} else {
					la[0]=v4; la[1]=v3; la[2]=v2;
					la[3]=v1; ln=4;
				}
			}
		}
	}
	int e = 0;
	const int *ch[2] = {la, ra};
	int cn[2] = {ln, rn};
	for (int c = 0; c < 2 && e < 4; c++)
		for (int k = cn[c] - 1; k >= 1 && e < 4; k--) {
			int a = ch[c][k], b = ch[c][k-1];
			if (!gx2_edge_pack(qd + e * 8, X[a], Y[a], X[b], Y[b],
			                   U[a], V[a], U[b], V[b]))
				return 0;
			if (qs) {
				qs[e * 2]     = (float)(int)(cs[a] & 0xffffff);
				qs[e * 2 + 1] = (float)(int)(cs[b] & 0xffffff);
			}
			e++;
		}
	for (; e < 4; e++) {
		for (int k = 0; k < 8; k++) qd[e * 8 + k] = 0.0f;
		if (qs) qs[e * 2] = qs[e * 2 + 1] = 0.0f;
	}
	return 1;
}
static int gx2_quad_edges(const short *xs, const short *ys,
                          const int *us, const int *vs, float *qd)
{
	return gx2_quad_edges_i(xs, ys, us, vs, NULL, qd, NULL);
}

static int gx2_tri_edges(const short *xs, const short *ys,
                         const int *us, const int *vs, float *qd)
{
	int s[3] = {0, 1, 2};
	if (ys[s[0]] > ys[s[1]]) { int t = s[0]; s[0] = s[1]; s[1] = t; }
	if (ys[s[0]] > ys[s[2]]) { int t = s[0]; s[0] = s[2]; s[2] = t; }
	if (ys[s[1]] > ys[s[2]]) { int t = s[1]; s[1] = s[2]; s[2] = t; }
	int v1 = s[0], v2 = s[1], v3 = s[2];
	int height = ys[v3] - ys[v1];
	if (height == 0) return 0;
	int temp = (((int)ys[v2] - ys[v1]) << 16) / height;
	int longest = temp * (xs[v3] - xs[v1]) +
	              (((int)xs[v1] - xs[v2]) << 16);
	if (longest == 0) return 0;
	if (longest < 0) { if (longest > -0x1000) longest = -0x1000; }
	else             { if (longest <  0x1000) longest =  0x1000; }

	long long nu = (long long)temp * (((long long)us[v3] - us[v1]) << 6)
	             + (((long long)us[v1] - us[v2]) << 22);
	long long nv = (long long)temp * (((long long)vs[v3] - vs[v1]) << 6)
	             + (((long long)vs[v1] - vs[v2]) << 22);
	long long dru = (nu << 10) / longest;
	long long drv = (nv << 10) / longest;

	const int ee[3][2] = {{v1, v3}, {v1, v2}, {v2, v3}};
	for (int e = 0; e < 3; e++) {
		int a = ee[e][0], b = ee[e][1];
		if (!gx2_edge_pack(qd + e * 8, xs[a], ys[a], xs[b], ys[b],
		                   us[a], vs[a], us[b], vs[b]))
			return 0;
	}
	float *o = qd + 3 * 8;
	o[0]=-32767.0f; o[1]=0.0f; o[2]=0.0f; o[3]=0.0f;
	int32_t d32[2] = {(int32_t)((dru / 16) * 16),
	                  (int32_t)((drv / 16) * 16)};
	for (int k = 0; k < 2; k++) {
		o[4 + k*2]     = (float)(d32[k] & 0xffff);
		o[4 + k*2 + 1] = (float)(d32[k] >> 16);
	}
	return 1;
}

#endif
