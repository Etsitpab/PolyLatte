/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef GX2_SPAN_GROW_H
#define GX2_SPAN_GROW_H

#include <string.h>
#include <stdint.h>
#include <math.h>

#ifndef GX2_SPAN_DELTA
#define GX2_SPAN_DELTA 2.0f
#endif
#ifndef GX2_SPAN_MITER
#define GX2_SPAN_MITER 3.0f
#endif

static int gx2_span_grow_tri(const float *xy, float *gxy, float delta)
{
	float ax = xy[0], ay = xy[1], bx = xy[2], by = xy[3],
	      cx = xy[4], cy = xy[5];
	float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
	if (area > -0.5f && area < 0.5f)
		return 0;
	const float px_[3] = {ax, bx, cx}, py_[3] = {ay, by, cy};
	float nx[3], ny[3];
	for (int i = 0; i < 3; i++) {
		int j = (i + 1) % 3, k = (i + 2) % 3;
		float ex = px_[j] - px_[i], ey = py_[j] - py_[i];
		float l = ex * ex + ey * ey;
		if (l < 1e-12f) return 0;
		l = 1.0f / sqrtf(l);
		float ox = ey * l, oy = -ex * l;
		if (ox * (px_[k] - px_[i]) + oy * (py_[k] - py_[i]) > 0.0f) {
			ox = -ox; oy = -oy;
		}
		nx[i] = ox; ny[i] = oy;
	}
	for (int i = 0; i < 3; i++) {
		int h = (i + 2) % 3;
		float sx = nx[h] + nx[i], sy = ny[h] + ny[i];
		float sl = sx * sx + sy * sy;
		if (sl < 1e-4f) {
			int a = (i + 1) % 3, b = (i + 2) % 3;
			float mx = px_[i] - 0.5f * (px_[a] + px_[b]);
			float my = py_[i] - 0.5f * (py_[a] + py_[b]);
			float ml = sqrtf(mx * mx + my * my);
			if (ml < 1e-6f) { gxy[i*2]=px_[i]; gxy[i*2+1]=py_[i]; }
			else { gxy[i*2]=px_[i]+mx/ml*delta; gxy[i*2+1]=py_[i]+my/ml*delta; }
			continue;
		}
		sl = sqrtf(sl);
		float dlen = 2.0f * delta / sl;
		if (dlen > GX2_SPAN_MITER * delta) dlen = GX2_SPAN_MITER * delta;
		gxy[i * 2]     = px_[i] + sx / sl * dlen;
		gxy[i * 2 + 1] = py_[i] + sy / sl * dlen;
	}
	return 1;
}

static void gx2_span_bary(const float *xy, float px, float py,
                          float *l0, float *l1, float *l2)
{
	float ax = xy[0], ay = xy[1], bx = xy[2], by = xy[3],
	      cx = xy[4], cy = xy[5];
	float d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
	if (d > -1e-12f && d < 1e-12f) { *l0 = 1.0f; *l1 = *l2 = 0.0f; return; }
	float w0 = ((by - cy) * (px - cx) + (cx - bx) * (py - cy)) / d;
	float w1 = ((cy - ay) * (px - cx) + (ax - cx) * (py - cy)) / d;
	*l0 = w0; *l1 = w1; *l2 = 1.0f - w0 - w1;
}

static int gx2_span_clamp8(float f)
{
	int v = (int)(f + 0.5f);
	return v < 0 ? 0 : v > 255 ? 255 : v;
}

static int gx2_span_grow(uint16_t *ix, int ntris,
                         float *xy, float *uv, unsigned char *col,
                         float *qd, int vfree,
                         const float *qd_op)
{
	int nw = 0;
	for (int t = 0; t < ntris; t++) {
		uint16_t *tp = ix + t * 3;
		float txy[6], tuv[6], gxy[6];
		unsigned char tcol[12];
		for (int k = 0; k < 3; k++) {
			int s = tp[k];
			txy[k * 2] = xy[s * 2]; txy[k * 2 + 1] = xy[s * 2 + 1];
			tuv[k * 2] = uv[s * 2]; tuv[k * 2 + 1] = uv[s * 2 + 1];
			memcpy(tcol + k * 4, col + s * 4, 4);
		}
		if (!gx2_span_grow_tri(txy, gxy, GX2_SPAN_DELTA))
			continue;
		for (int k = 0; k < 3; k++) {
			int g = vfree + nw;
			float l0, l1, l2, t = 1.0f;
			gx2_span_bary(txy, gxy[k * 2], gxy[k * 2 + 1],
			              &l0, &l1, &l2);
			for (int c = 0; c < 4; c++) {
				float ec = l0 * tcol[c] + l1 * tcol[4 + c] +
				           l2 * tcol[8 + c];
				if (ec < 0.0f || ec > 255.0f) {
					float sc = tcol[k * 4 + c], d = ec - sc,
					      tb = ((ec > 255.0f ? 255.0f : 0.0f) - sc) / d;
					if (tb < t) t = tb;
				}
			}
			if (t < 1.0f) {
				float e[3] = {0, 0, 0}; e[k] = 1.0f;
				float u0 = l0, u1 = l1, u2 = l2;
				l0 = e[0] + t * (u0 - e[0]);
				l1 = e[1] + t * (u1 - e[1]);
				l2 = e[2] + t * (u2 - e[2]);
				gxy[k * 2]     = txy[k * 2]     + t * (gxy[k * 2] - txy[k * 2]);
				gxy[k * 2 + 1] = txy[k * 2 + 1] + t * (gxy[k * 2 + 1] - txy[k * 2 + 1]);
			}
			xy[g * 2] = gxy[k * 2]; xy[g * 2 + 1] = gxy[k * 2 + 1];
			uv[g * 2]     = l0 * tuv[0] + l1 * tuv[2] + l2 * tuv[4];
			uv[g * 2 + 1] = l0 * tuv[1] + l1 * tuv[3] + l2 * tuv[5];
			for (int c = 0; c < 4; c++)
				col[g * 4 + c] = (unsigned char)gx2_span_clamp8(
					l0 * tcol[c] + l1 * tcol[4 + c] +
					l2 * tcol[8 + c]);
			if (qd) {
				if (qd_op)
					memcpy(qd + g * 32, qd_op, 128);
				else {
					static const int ee[3][2] =
					    {{0, 1}, {1, 2}, {2, 0}};
					float *o = qd + g * 32;
					for (int e = 0; e < 3; e++) {
						int A = ee[e][0], B = ee[e][1];
						int a = A, b = B;
						if (txy[a * 2 + 1] > txy[b * 2 + 1] ||
						    (txy[a * 2 + 1] == txy[b * 2 + 1] &&
						     txy[a * 2] > txy[b * 2]))
							{ a = B; b = A; }
						gx2_edge_pack(o + e * 8,
							(int)(txy[a * 2] + 0.5f),
							(int)(txy[a * 2 + 1] + 0.5f),
							(int)(txy[b * 2] + 0.5f),
							(int)(txy[b * 2 + 1] + 0.5f),
							0, 0, 0, 0);
					}
					for (int k2 = 24; k2 < 32; k2++) o[k2] = 0.0f;
				}
			}
			tp[k] = (uint16_t)g;
			nw++;
		}
	}
	return nw;
}

static int gx2_span_grow_quad(uint16_t *ix, float *xy, float *uv,
                              unsigned char *col, float *qd, int vfree,
                              const float *qd_op, float delta)
{
	uint16_t *t0 = ix, *t1 = ix + 3;
	int sh[2], ns = 0, c = -1, d = -1;
	for (int i = 0; i < 3 && ns < 3; i++) {
		int in = 0;
		for (int j = 0; j < 3; j++)
			if (t0[i] == t1[j]) in = 1;
		if (in) sh[ns++] = t0[i]; else c = t0[i];
	}
	for (int j = 0; j < 3; j++) {
		int in = 0;
		for (int i = 0; i < 3; i++)
			if (t1[j] == t0[i]) in = 1;
		if (!in) d = t1[j];
	}
	if (ns != 2 || c < 0 || d < 0) return -1;
	int A = sh[0], B = sh[1];
	const int ov[4] = {A, c, B, d};
	float px_[4], py_[4];
	for (int i = 0; i < 4; i++) {
		px_[i] = xy[ov[i] * 2]; py_[i] = xy[ov[i] * 2 + 1];
	}
	float nx[4], ny[4];
	for (int i = 0; i < 4; i++) {
		int j = (i + 1) & 3;
		float ex = px_[j] - px_[i], ey = py_[j] - py_[i];
		float l = ex * ex + ey * ey;
		if (l < 1e-12f) return -1;
		l = 1.0f / sqrtf(l);
		float ox = ey * l, oy = -ex * l;
		int r1 = (i + 2) & 3, r2 = (i + 3) & 3;
		float s1 = ox * (px_[r1] - px_[i]) + oy * (py_[r1] - py_[i]);
		float s2 = ox * (px_[r2] - px_[i]) + oy * (py_[r2] - py_[i]);
		float smax = s1 > s2 ? s1 : s2;
		float smin = s1 < s2 ? s1 : s2;
		if (smax > 1e-4f && smin < -1e-4f) return -1;
		if (smax > 1e-4f) { ox = -ox; oy = -oy; }
		nx[i] = ox; ny[i] = oy;
	}
	float wind2 = 0.0f;
	for (int i = 0; i < 4; i++) {
		int j = (i + 1) & 3;
		wind2 += px_[i] * py_[j] - px_[j] * py_[i];
	}
	for (int i = 0; i < 4; i++) {
		int h = (i + 3) & 3, j = (i + 1) & 3;
		float cr = (px_[i] - px_[h]) * (py_[j] - py_[i])
		         - (py_[i] - py_[h]) * (px_[j] - px_[i]);
		if (wind2 * cr < 0.0f) return -1;
	}
	float gpx[4], gpy[4];
	for (int i = 0; i < 4; i++) {
		int h = (i + 3) & 3;
		float sx = nx[h] + nx[i], sy = ny[h] + ny[i];
		float sl = sx * sx + sy * sy;
		if (sl < 1e-4f) {
			int j = (i + 1) & 3;
			float mx = px_[i] - 0.5f * (px_[h] + px_[j]);
			float my = py_[i] - 0.5f * (py_[h] + py_[j]);
			float ml = sqrtf(mx * mx + my * my);
			if (ml < 1e-6f) { gpx[i]=px_[i]; gpy[i]=py_[i]; }
			else { gpx[i]=px_[i]+mx/ml*delta; gpy[i]=py_[i]+my/ml*delta; }
			continue;
		}
		sl = sqrtf(sl);
		float dlen = 2.0f * delta / sl;
		if (dlen > GX2_SPAN_MITER * delta) dlen = GX2_SPAN_MITER * delta;
		gpx[i] = px_[i] + sx / sl * dlen;
		gpy[i] = py_[i] + sy / sl * dlen;
	}
	struct { float x, y; } gpos[4];
	for (int i = 0; i < 4; i++) { gpos[i].x = gpx[i]; gpos[i].y = gpy[i]; }
	float tsh[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	for (int t = 0; t < 2; t++) {
		uint16_t *tp = ix + t * 3;
		float txy[6]; unsigned char tcol2[12];
		for (int k = 0; k < 3; k++) {
			int s = tp[k];
			txy[k * 2] = xy[s * 2]; txy[k * 2 + 1] = xy[s * 2 + 1];
			memcpy(tcol2 + k * 4, col + s * 4, 4);
		}
		for (int k = 0; k < 3; k++) {
			int oi;
			for (oi = 0; oi < 4 && ov[oi] != tp[k]; oi++);
			float l0, l1, l2;
			gx2_span_bary(txy, gpos[oi].x, gpos[oi].y,
			              &l0, &l1, &l2);
			for (int c = 0; c < 4; c++) {
				float ec = l0 * tcol2[c] + l1 * tcol2[4 + c] +
				           l2 * tcol2[8 + c];
				if (ec < 0.0f || ec > 255.0f) {
					float sc = tcol2[k * 4 + c], d = ec - sc,
					      tb = ((ec > 255.0f ? 255.0f : 0.0f) - sc) / d;
					if (tb < tsh[oi]) tsh[oi] = tb;
				}
			}
		}
	}
	int nw = 0;
	for (int t = 0; t < 2; t++) {
		uint16_t *tp = ix + t * 3;
		float txy[6], tuv[6];
		unsigned char tcol[12];
		for (int k = 0; k < 3; k++) {
			int s = tp[k];
			txy[k * 2] = xy[s * 2]; txy[k * 2 + 1] = xy[s * 2 + 1];
			tuv[k * 2] = uv[s * 2]; tuv[k * 2 + 1] = uv[s * 2 + 1];
			memcpy(tcol + k * 4, col + s * 4, 4);
		}
		for (int k = 0; k < 3; k++) {
			int s = tp[k], oi;
			for (oi = 0; oi < 4 && ov[oi] != s; oi++);
			int g = vfree + nw;
			float l0, l1, l2, t = tsh[oi], gx_ = gpos[oi].x,
			      gy_ = gpos[oi].y;
			gx2_span_bary(txy, gx_, gy_, &l0, &l1, &l2);
			if (t < 1.0f) {
				float e[3] = {0, 0, 0}; e[k] = 1.0f;
				float u0 = l0, u1 = l1, u2 = l2;
				l0 = e[0] + t * (u0 - e[0]);
				l1 = e[1] + t * (u1 - e[1]);
				l2 = e[2] + t * (u2 - e[2]);
				gx_ = txy[k * 2]     + t * (gx_ - txy[k * 2]);
				gy_ = txy[k * 2 + 1] + t * (gy_ - txy[k * 2 + 1]);
			}
			xy[g * 2] = gx_; xy[g * 2 + 1] = gy_;
			uv[g * 2]     = l0 * tuv[0] + l1 * tuv[2] + l2 * tuv[4];
			uv[g * 2 + 1] = l0 * tuv[1] + l1 * tuv[3] + l2 * tuv[5];
			for (int cc = 0; cc < 4; cc++)
				col[g * 4 + cc] = (unsigned char)gx2_span_clamp8(
					l0 * tcol[cc] + l1 * tcol[4 + cc] +
					l2 * tcol[8 + cc]);
			if (qd) {
				if (qd_op)
					memcpy(qd + g * 32, qd_op, 128);
				else {
					static const int ee[3][2] =
					    {{0, 1}, {1, 2}, {2, 0}};
					float *o = qd + g * 32;
					for (int e = 0; e < 3; e++) {
						int a = ee[e][0], b = ee[e][1];
						if (txy[a * 2 + 1] > txy[b * 2 + 1] ||
						    (txy[a * 2 + 1] == txy[b * 2 + 1] &&
						     txy[a * 2] > txy[b * 2]))
							{ int tt = a; a = b; b = tt; }
						gx2_edge_pack(o + e * 8,
							(int)(txy[a * 2] + 0.5f),
							(int)(txy[a * 2 + 1] + 0.5f),
							(int)(txy[b * 2] + 0.5f),
							(int)(txy[b * 2 + 1] + 0.5f),
							0, 0, 0, 0);
					}
					for (int k2 = 24; k2 < 32; k2++) o[k2] = 0.0f;
				}
			}
			tp[k] = (uint16_t)g;
			nw++;
		}
	}
	return nw;
}

#endif
